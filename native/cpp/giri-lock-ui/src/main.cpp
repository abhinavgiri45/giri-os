/*
 * Giri OS — Native C++20 / Qt6 Circle-Free Lock Screen Backdrop Renderer
 *
 * Pure visual presentation component integrated with GiriOS::shell_core,
 * GiriOS::giriaccounts, and GiriOS::girisys.
 *
 * DESIGN & SECURITY CONTRACT:
 * - Zero circles, rings, dials, halos, or elliptical drawing calls anywhere.
 * - Minimal architectural frosted-glass card with rounded-square identity
 *   badge and integrated rectangular password prompt field.
 * - NEVER accepts, compares, stores, or logs passwords.
 * - Stock Debian 12 `i3lock -u -e -i <png>` exclusively owns X11 grabs
 *   and PAM authentication.
 */

#include <QColor>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRectF>
#include <QScreen>
#include <QString>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <string>
#include <unistd.h>
#include <utility>

#include "girishell/LockLayout.hpp"
#include "girishell/PersonalizationConfig.hpp"

extern "C" {
#include "giriaccounts/giriaccounts.h"
#include "girisys/girisys.h"
}

namespace {

QImage coverScale(const QImage& src, int targetW, int targetH) {
    if (src.isNull() || src.width() <= 0 || src.height() <= 0) {
        return QImage(targetW, targetH, QImage::Format_RGB32);
    }
    const QImage scaled = src.scaled(targetW, targetH, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const int ox = (scaled.width() - targetW) / 2;
    const int oy = (scaled.height() - targetH) / 2;
    return scaled.copy(ox, oy, targetW, targetH);
}

QImage fastSoftBlur(const QImage& src, int downscale) {
    if (downscale <= 1 || src.isNull()) {
        return src;
    }
    const int sw = std::max(8, src.width() / downscale);
    const int sh = std::max(8, src.height() / downscale);
    // Lightweight smooth box approximation: zero heavy GPU dependency (Intel HD 2000 safe)
    const QImage tiny = src.scaled(sw, sh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return tiny.scaled(src.width(), src.height(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

QString resolveWallpaperPath() {
    const QStringList candidates = {
        QStringLiteral("/usr/share/backgrounds/giri-os/wallpaper_001.png"),
        QStringLiteral("branding/wallpapers/wallpaper_001.png"),
    };
    for (const auto& path : candidates) {
        if (QFileInfo::exists(path)) {
            return path;
        }
    }
    return {};
}

struct LockIdentity {
    QString displayName;
    QString username;
    QString avatarPath;
};

LockIdentity resolveIdentity() {
    giri_accounts_list_t list{};
    if (giri_accounts_discover(nullptr, &list) == GIRI_ACCOUNTS_OK) {
        for (std::size_t i = 0; i < list.count; ++i) {
            if (list.entries[i].is_current) {
                return {
                    QString::fromUtf8(list.entries[i].display_name),
                    QString::fromUtf8(list.entries[i].username),
                    QString::fromUtf8(list.entries[i].avatar_path)
                };
            }
        }
    }
    const char* envUser = std::getenv("USER");
    const QString u = (envUser && envUser[0] != '\0') ? QString::fromUtf8(envUser) : QStringLiteral("user");
    return {u, u, {}};
}

QImage renderLockImage(int width, int height, const QColor& accent, bool reducedMotion) {
    const giri::shell::LockScreenGeometry g = giri::shell::computeLockLayout(width, height);
    QImage canvas(g.width, g.height, QImage::Format_RGB32);
    canvas.fill(QColor(QStringLiteral("#050811")));

    const QString wpPath = resolveWallpaperPath();
    if (!wpPath.isEmpty()) {
        QImage wp(wpPath);
        if (!wp.isNull()) {
            QImage fitted = coverScale(wp, g.width, g.height);
            if (!reducedMotion) {
                fitted = fastSoftBlur(fitted, g.width >= 1280 ? 12 : 8);
            }
            QPainter bgPainter(&canvas);
            bgPainter.drawImage(0, 0, fitted);
        }
    }

    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    // Calm midnight-navy atmospheric veil (zero circular blobs/halos)
    p.fillRect(QRectF(0, 0, g.width, g.height), QColor(5, 8, 17, 132));

    // Top brand header
    const int padX = g.compact ? 18 : 28;
    const int topY = g.compact ? 16 : 24;
    QFont brandFont(QStringLiteral("Inter"), g.compact ? 11 : 13, QFont::Bold);
    p.setFont(brandFont);
    p.setPen(QColor(241, 245, 249, 235));
    p.drawText(QRectF(padX, topY, 240, 28), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Giri OS"));

    // Honest battery status (shown only if real hardware battery exists)
    giri_sys_battery_t bat{};
    if (giri_sys_query_battery(nullptr, &bat) == GIRI_SYS_OK && bat.available && bat.present) {
        QFont stFont(QStringLiteral("Inter"), g.compact ? 10 : 12, QFont::Normal);
        p.setFont(stFont);
        p.setPen(QColor(148, 163, 184, 225));
        const QString batStr = QStringLiteral("Battery %1%").arg(bat.percent);
        p.drawText(QRectF(g.width - padX - 220, topY, 220, 28), Qt::AlignRight | Qt::AlignVCenter, batStr);
    }

    // Hero local clock & date
    const QDateTime now = QDateTime::currentDateTime();
    QFont clockFont(QStringLiteral("Inter"), g.clockSize, QFont::Bold);
    p.setFont(clockFont);
    p.setPen(QColor(241, 245, 249, 248));
    p.drawText(QRectF(0, g.clockY - 8, g.width, g.clockSize + 24), Qt::AlignHCenter | Qt::AlignVCenter, now.toString(QStringLiteral("HH:mm")));

    QFont dateFont(QStringLiteral("Inter"), g.dateSize, QFont::Normal);
    p.setFont(dateFont);
    p.setPen(QColor(148, 163, 184, 230));
    p.drawText(QRectF(0, g.dateY, g.width, g.dateSize + 14), Qt::AlignHCenter | Qt::AlignVCenter, now.toString(QStringLiteral("dddd, MMMM d")));

    // Minimal frosted-glass rounded-rectangle card (ZERO circles/rings)
    const QRectF cardRect(g.cardX0, g.cardY0, g.cardX1 - g.cardX0, g.cardY1 - g.cardY0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 88));
    p.drawRoundedRect(cardRect.translated(0, 10), g.cardRadius + 2, g.cardRadius + 2);

    p.setBrush(QColor(10, 17, 34, 198));
    p.setPen(QPen(QColor(34, 54, 92, 225), 1.0));
    p.drawRoundedRect(cardRect, g.cardRadius, g.cardRadius);

    // Subtle top accent hairline sheen
    QColor spec = accent;
    spec.setAlpha(140);
    p.setPen(QPen(spec, 1.5));
    p.drawLine(QPointF(g.cardX0 + g.cardRadius, g.cardY0 + 1), QPointF(g.cardX1 - g.cardRadius, g.cardY0 + 1));

    // Rounded-square identity badge (zero circular avatar ring)
    const auto ident = resolveIdentity();
    const QString dispName = ident.displayName;
    const QString userName = ident.username;
    const QRectF badgeRect(g.cx - g.badgeSize / 2.0, g.badgeY0, g.badgeSize, g.badgeSize);
    bool drewAvatar = false;
    if (!ident.avatarPath.isEmpty()) {
        const QFileInfo afi(ident.avatarPath);
        if (afi.exists() && afi.isFile() && !afi.isSymLink() && afi.isReadable() && afi.size() <= 4 * 1024 * 1024) {
            QImage rawAv(ident.avatarPath);
            if (!rawAv.isNull()) {
                QImage scaled = rawAv.scaled(g.badgeSize, g.badgeSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
                const int sx = std::max(0, (scaled.width() - g.badgeSize) / 2);
                const int sy = std::max(0, (scaled.height() - g.badgeSize) / 2);
                p.save();
                QPainterPath clipPath;
                clipPath.addRoundedRect(badgeRect, g.badgeRadius, g.badgeRadius);
                p.setClipPath(clipPath);
                p.drawImage(badgeRect, scaled.copy(sx, sy, g.badgeSize, g.badgeSize));
                p.restore();
                QColor badgeRim = accent;
                badgeRim.setAlpha(190);
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(badgeRim, 2.0));
                p.drawRoundedRect(badgeRect, g.badgeRadius, g.badgeRadius);
                drewAvatar = true;
            }
        }
    }
    if (!drewAvatar) {
        QColor badgeRim = accent;
        badgeRim.setAlpha(190);
        p.setBrush(QColor(18, 39, 74, 242));
        p.setPen(QPen(badgeRim, 2.0));
        p.drawRoundedRect(badgeRect, g.badgeRadius, g.badgeRadius);

        QFont initFont(QStringLiteral("Inter"), std::max(14, g.badgeSize / 2), QFont::Bold);
        p.setFont(initFont);
        p.setPen(QColor(241, 245, 249, 248));
        const QString initial = dispName.isEmpty() ? QStringLiteral("U") : dispName.left(1).toUpper();
        p.drawText(badgeRect, Qt::AlignCenter, initial);
    }

    // Display name & @username
    QFont nameFont(QStringLiteral("Inter"), g.compact ? 14 : 17, QFont::Bold);
    p.setFont(nameFont);
    p.setPen(QColor(241, 245, 249, 248));
    p.drawText(QRectF(g.cardX0 + 16, g.nameY, cardRect.width() - 32, 26), Qt::AlignCenter, dispName.left(28));

    QFont handleFont(QStringLiteral("Inter"), g.compact ? 9 : 10, QFont::Normal);
    p.setFont(handleFont);
    p.setPen(QColor(100, 116, 139, 220));
    p.drawText(QRectF(g.cardX0 + 16, g.handleY, cardRect.width() - 32, 18), Qt::AlignCenter, QStringLiteral("@") + userName);

    // Integrated rectangular password prompt field
    const QRectF promptRect(g.promptX0, g.promptY0, g.promptX1 - g.promptX0, g.promptY1 - g.promptY0);
    p.setBrush(QColor(13, 22, 41, 224));
    p.setPen(QPen(QColor(39, 64, 110, 220), 1.0));
    p.drawRoundedRect(promptRect, 12.0, 12.0);

    QColor promptAccent = accent;
    promptAccent.setAlpha(150);
    p.setPen(QPen(promptAccent, 1.5));
    p.drawLine(QPointF(g.promptX0 + 18, g.promptY1 - 1), QPointF(g.promptX1 - 18, g.promptY1 - 1));

    QFont hintFont(QStringLiteral("Inter"), g.compact ? 10 : 11, QFont::Normal);
    p.setFont(hintFont);
    p.setPen(QColor(148, 163, 184, 235));
    p.drawText(promptRect, Qt::AlignCenter, QStringLiteral("Type password and press Enter"));

    // Honest PAM attribution
    QFont secFont(QStringLiteral("Inter"), g.compact ? 9 : 10, QFont::Normal);
    p.setFont(secFont);
    p.setPen(QColor(100, 116, 139, 205));
    p.drawText(QRectF(g.cardX0 + 12, g.securityCaptionY, cardRect.width() - 24, 18), Qt::AlignCenter, QStringLiteral("Protected by PAM  •  i3lock"));

    // Privacy footer (high-contrast pill readable over both light and dark wallpapers)
    const QRectF footRect(g.cx - 140.0, g.height - (g.compact ? 36 : 44), 280.0, 26.0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(5, 8, 17, 175));
    p.drawRoundedRect(footRect, 13.0, 13.0);
    QFont footFont(QStringLiteral("Inter"), g.compact ? 9 : 10, QFont::Medium);
    p.setFont(footFont);
    p.setPen(QColor(226, 232, 240, 240));
    p.drawText(footRect, Qt::AlignCenter, QStringLiteral("Notifications paused while locked"));

    return canvas;
}

}  // namespace

int main(int argc, char* argv[]) {
    if (std::getenv("QT_QPA_PLATFORM") == nullptr) {
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    }
    QGuiApplication app(argc, argv);

    bool verifyOnly = false;
    QString outPath;
    int width = 0;
    int height = 0;

    auto parseDim = [](const char* s, int lo, int hi) -> int {
        if (!s || *s == '\0') {
            return 0;
        }
        errno = 0;
        char* endp = nullptr;
        const long v = std::strtol(s, &endp, 10);
        if (errno != 0 || endp == s || *endp != '\0' || v < lo || v > hi) {
            return 0;
        }
        return static_cast<int>(v);
    };

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--verify") {
            verifyOnly = true;
        } else if (arg == "--render" && i + 1 < argc) {
            outPath = QString::fromLocal8Bit(argv[++i]);
        } else if (arg == "--width" && i + 1 < argc) {
            width = parseDim(argv[++i], 640, 7680);
        } else if (arg == "--height" && i + 1 < argc) {
            height = parseDim(argv[++i], 480, 4320);
        }
    }

    if (verifyOnly) {
        const int res[6][2] = {{1920, 1080}, {1600, 900}, {1366, 768}, {1280, 720}, {1024, 768}, {800, 600}};
        for (const auto& pair : res) {
            const auto g = giri::shell::computeLockLayout(pair[0], pair[1]);
            if (g.cardY0 <= g.dateY + g.dateSize || g.promptY0 <= g.handleY + 14 || g.promptY1 >= g.securityCaptionY) {
                std::cerr << "FAIL: layout overlap at " << pair[0] << "x" << pair[1] << "\n";
                return 1;
            }
        }
        std::cout << "GIRI_LOCK_UI_NATIVE_OK\n";
        return 0;
    }

    if (outPath.isEmpty()) {
        std::cerr << "Usage: giri-lock-ui-native --verify | --render <output.png> [--width W --height H]\n";
        return 2;
    }

    if (width < 640 || height < 480) {
        if (const QScreen* scr = QGuiApplication::primaryScreen()) {
            width = scr->geometry().width();
            height = scr->geometry().height();
        }
        if (width < 640 || height < 480) {
            width = 1920;
            height = 1080;
        }
    }

    giri::shell::PersonalizationConfig cfg;
    cfg.validate();
    const QImage img = renderLockImage(width, height, QColor(QString::fromStdString(cfg.appearance().accentHex)), cfg.appearance().reducedMotion);
    const QByteArray encodedPath = QFile::encodeName(outPath);
    const int fd = ::open(encodedPath.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        std::cerr << "ERROR: Refusing unsafe or unwritable lock backdrop path\n";
        return 3;
    }
    QFile outFile;
    if (!outFile.open(fd, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        std::cerr << "ERROR: Failed to open lock backdrop descriptor\n";
        return 3;
    }
    if (!img.save(&outFile, "PNG") || !outFile.flush()) {
        std::cerr << "ERROR: Failed to save lock backdrop PNG\n";
        return 3;
    }
    outFile.close();
    return 0;
}
