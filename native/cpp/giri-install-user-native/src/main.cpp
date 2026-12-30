/*
 * Giri OS — Passwordless First-User Setup Step (giri-install-user-native)
 *
 * Collects display name, Linux username, hostname, and optional profile picture
 * BEFORE launching Calamares (with stock `users` module removed so zero password
 * creation or confirmation fields ever appear during installation).
 *
 * SECURITY CONTRACT:
 * - Zero password fields, zero temporary/default/generated/empty passwords.
 * - Target account is created with a locked password entry (`!`) and local
 *   display-manager automatic login; root stays locked; SSH password login off.
 * - No unrestricted NOPASSWD: ALL sudoers entry is ever written.
 */

#include "giriglass/GiriBranding.hpp"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>

namespace {

constexpr qint64 kMaxAvatarBytes = 4 * 1024 * 1024;
constexpr const char* kHandoffDir = "/run/giri-install";
constexpr const char* kHandoffJson = "/run/giri-install/user.json";
constexpr const char* kHandoffAvatar = "/run/giri-install/avatar.png";

bool isValidUsername(const QString& u) {
    static const QRegularExpression re(QStringLiteral("^[a-z_][a-z0-9_-]{0,31}$"));
    if (!re.match(u).hasMatch()) {
        return false;
    }
    static const std::set<QString> kReserved = {
        QStringLiteral("root"), QStringLiteral("giri"), QStringLiteral("user"),
        QStringLiteral("nobody"), QStringLiteral("daemon"), QStringLiteral("bin"),
        QStringLiteral("sys"), QStringLiteral("sync"), QStringLiteral("mail"),
        QStringLiteral("www-data"), QStringLiteral("backup"), QStringLiteral("lightdm"),
        QStringLiteral("messagebus"), QStringLiteral("sshd"), QStringLiteral("sudo")
    };
    return kReserved.count(u) == 0;
}

bool isValidHostname(const QString& h) {
    static const QRegularExpression re(QStringLiteral("^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$"));
    return re.match(h).hasMatch();
}

QString suggestUsername(const QString& displayName) {
    QString out;
    for (const QChar c : displayName.toLower()) {
        if ((c >= QLatin1Char('a') && c <= QLatin1Char('z')) ||
            (c >= QLatin1Char('0') && c <= QLatin1Char('9'))) {
            out.append(c);
        } else if (out.isEmpty()) {
            continue;
        } else if (c == QLatin1Char(' ') || c == QLatin1Char('-') || c == QLatin1Char('_')) {
            break;
        }
    }
    if (out.isEmpty() || out.front().isDigit()) {
        return QStringLiteral("owner");
    }
    return out.left(24);
}

QJsonObject buildPayload(const QString& displayName, const QString& username, const QString& hostname, bool hasAvatar) {
    QJsonObject obj;
    obj.insert(QStringLiteral("schema_version"), 1);
    obj.insert(QStringLiteral("display_name"), displayName);
    obj.insert(QStringLiteral("username"), username);
    obj.insert(QStringLiteral("hostname"), hostname);
    obj.insert(QStringLiteral("passwordless_local_autologin"), true);
    obj.insert(QStringLiteral("has_avatar"), hasAvatar);
    return obj;
}

QPixmap renderAvatarPreview(const QImage& img, const QString& initial, int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QRectF r(1.0, 1.0, size - 2.0, size - 2.0);
    QPainterPath clip;
    clip.addRoundedRect(r, 16.0, 16.0);
    if (!img.isNull()) {
        QImage sc = img.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const int sx = std::max(0, (sc.width() - size) / 2);
        const int sy = std::max(0, (sc.height() - size) / 2);
        p.save();
        p.setClipPath(clip);
        p.drawImage(r, sc.copy(sx, sy, size, size));
        p.restore();
    } else {
        p.fillPath(clip, QColor(18, 39, 74));
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(size / 2);
        p.setFont(f);
        p.setPen(QColor(241, 245, 249));
        p.drawText(r, Qt::AlignCenter, initial.isEmpty() ? QStringLiteral("U") : initial.left(1).toUpper());
    }
    p.setPen(QPen(QColor(56, 189, 248, 190), 1.5));
    p.drawPath(clip);
    return pm;
}

class InstallUserWindow final : public QWidget {
public:
    explicit InstallUserWindow(const QString& outJson, const QString& outAvatar, QWidget* parent = nullptr)
        : QWidget(parent)
        , m_outJson(outJson)
        , m_outAvatar(outAvatar) {
        setWindowTitle(QStringLiteral("Giri OS 0.1.0-beta.1 — First Account Setup"));
        setWindowIcon(giri::glass::GiriBranding::brandIcon());
        setMinimumSize(580, 470);
        setStyleSheet(QStringLiteral(
            "QWidget { background: #080d1a; color: #f1f5f9; font-size: 13px; }"
            "QLineEdit { background: #0f1a33; border: 1px solid #243b66; border-radius: 8px; padding: 8px 10px; color: #f8fafc; }"
            "QLineEdit:focus { border-color: #38bdf8; }"
            "QPushButton { background: #162445; border: 1px solid #2a4577; border-radius: 8px; padding: 8px 16px; color: #f1f5f9; font-weight: 600; }"
            "QPushButton:hover { background: #1f3360; border-color: #38bdf8; }"
            "QPushButton#Primary { background: #2563eb; border-color: #38bdf8; color: #ffffff; }"
            "QPushButton#Primary:hover { background: #1d4ed8; }"
            "QLabel#Muted { color: #94a3b8; font-size: 12px; }"
            "QLabel#Err { color: #fca5a5; font-size: 12px; }"
        ));

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(28, 24, 28, 22);
        root->setSpacing(14);

        auto* hdr = new QHBoxLayout;
        hdr->setSpacing(12);
        auto* logoLbl = new QLabel(this);
        const QPixmap mark = giri::glass::GiriBranding::loadLogoPixmap(
            giri::glass::BrandAssetVariant::SquareMarkIcon, 40, 1.0);
        if (!mark.isNull()) logoLbl->setPixmap(mark);
        hdr->addWidget(logoLbl);
        auto* titles = new QVBoxLayout;
        titles->setSpacing(2);
        auto* h1 = new QLabel(QStringLiteral("Create Your Local Account"), this);
        h1->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 700; color: #f8fafc;"));
        auto* h2 = new QLabel(QStringLiteral("Giri OS 0.1.0-beta.1  •  Giri Horizon  •  Passwordless Local Setup"), this);
        h2->setObjectName(QStringLiteral("Muted"));
        titles->addWidget(h1);
        titles->addWidget(h2);
        hdr->addLayout(titles, 1);
        root->addLayout(hdr);

        auto* bodyRow = new QHBoxLayout;
        bodyRow->setSpacing(18);
        auto* avCol = new QVBoxLayout;
        avCol->setSpacing(8);
        m_avatarPreview = new QLabel(this);
        m_avatarPreview->setFixedSize(88, 88);
        m_avatarPreview->setPixmap(renderAvatarPreview({}, QStringLiteral("G"), 88));
        avCol->addWidget(m_avatarPreview, 0, Qt::AlignHCenter);
        auto* pickBtn = new QPushButton(QStringLiteral("Choose Picture..."), this);
        connect(pickBtn, &QPushButton::clicked, this, [this]() { choosePicture(); });
        auto* clearBtn = new QPushButton(QStringLiteral("Use Default"), this);
        connect(clearBtn, &QPushButton::clicked, this, [this]() {
            m_avatarImg = QImage();
            updateAvatar();
        });
        avCol->addWidget(pickBtn);
        avCol->addWidget(clearBtn);
        avCol->addStretch();
        bodyRow->addLayout(avCol);

        auto* form = new QFormLayout;
        form->setSpacing(10);
        m_nameEdit = new QLineEdit(this);
        m_nameEdit->setPlaceholderText(QStringLiteral("e.g. Abhinav Giri"));
        m_nameEdit->setAccessibleName(QStringLiteral("Display name"));
        m_userEdit = new QLineEdit(this);
        m_userEdit->setPlaceholderText(QStringLiteral("lowercase letters, digits, - or _"));
        m_userEdit->setAccessibleName(QStringLiteral("Linux username"));
        m_hostEdit = new QLineEdit(QStringLiteral("giri-horizon"), this);
        m_hostEdit->setAccessibleName(QStringLiteral("Computer hostname"));
        form->addRow(QStringLiteral("Display Name:"), m_nameEdit);
        form->addRow(QStringLiteral("Linux Username:"), m_userEdit);
        form->addRow(QStringLiteral("Computer Name:"), m_hostEdit);
        bodyRow->addLayout(form, 1);
        root->addLayout(bodyRow);

        connect(m_userEdit, &QLineEdit::textEdited, this, [this]() { m_userEdited = true; });
        connect(m_nameEdit, &QLineEdit::textChanged, this, [this](const QString& txt) {
            if (!m_userEdited) {
                m_userEdit->setText(suggestUsername(txt));
            }
            updateAvatar();
        });

        auto* note = new QLabel(QStringLiteral(
            "Passwordless local setup: No password is requested or assigned during installation. "
            "Your account is created with a locked password entry (not an empty or default password) and "
            "automatic local login enabled. Root remains locked, SSH password login is disabled, and no "
            "unrestricted NOPASSWD sudo rule is added. You may set a password later in Settings → Users & Accounts."), this);
        note->setObjectName(QStringLiteral("Muted"));
        note->setWordWrap(true);
        note->setStyleSheet(QStringLiteral(
            "background: #0d1730; border: 1px solid #1e335c; border-radius: 10px; padding: 10px 12px; color: #cbd5e1; font-size: 12px;"));
        root->addWidget(note);

        m_errLabel = new QLabel(this);
        m_errLabel->setObjectName(QStringLiteral("Err"));
        m_errLabel->setWordWrap(true);
        root->addWidget(m_errLabel);

        auto* btns = new QHBoxLayout;
        btns->addStretch();
        auto* cancelBtn = new QPushButton(QStringLiteral("Cancel"), this);
        connect(cancelBtn, &QPushButton::clicked, this, [this]() {
            QApplication::exit(1);
        });
        auto* nextBtn = new QPushButton(QStringLiteral("Continue to Installer"), this);
        nextBtn->setObjectName(QStringLiteral("Primary"));
        nextBtn->setDefault(true);
        connect(nextBtn, &QPushButton::clicked, this, [this]() { submit(); });
        btns->addWidget(cancelBtn);
        btns->addWidget(nextBtn);
        root->addLayout(btns);
        m_nameEdit->setFocus();
    }

private:
    QString m_outJson;
    QString m_outAvatar;
    bool m_userEdited{false};
    QImage m_avatarImg;
    QLabel* m_avatarPreview{nullptr};
    QLineEdit* m_nameEdit{nullptr};
    QLineEdit* m_userEdit{nullptr};
    QLineEdit* m_hostEdit{nullptr};
    QLabel* m_errLabel{nullptr};

    void updateAvatar() {
        const QString ch = m_nameEdit && !m_nameEdit->text().trimmed().isEmpty()
            ? m_nameEdit->text().trimmed().left(1)
            : QStringLiteral("G");
        if (m_avatarPreview) {
            m_avatarPreview->setPixmap(renderAvatarPreview(m_avatarImg, ch, 88));
        }
    }

    void choosePicture() {
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("Choose Optional Profile Picture"),
            QDir::homePath(), QStringLiteral("Images (*.png *.jpg *.jpeg)"));
        if (path.isEmpty()) return;
        const QFileInfo fi(path);
        if (!fi.exists() || !fi.isFile() || fi.isSymLink() || fi.size() <= 0 || fi.size() > kMaxAvatarBytes) {
            m_errLabel->setText(QStringLiteral("Choose a regular PNG or JPEG image under 4 MiB."));
            return;
        }
        QImageReader reader(path);
        const QByteArray fmt = reader.format().toLower();
        if (fmt != "png" && fmt != "jpeg" && fmt != "jpg") {
            m_errLabel->setText(QStringLiteral("Only PNG and JPEG profile pictures are supported."));
            return;
        }
        const QImage raw = reader.read();
        if (raw.isNull() || raw.width() < 16 || raw.height() < 16) {
            m_errLabel->setText(QStringLiteral("Selected image could not be decoded safely."));
            return;
        }
        const int side = std::min(raw.width(), raw.height());
        m_avatarImg = raw.copy((raw.width() - side) / 2, (raw.height() - side) / 2, side, side)
                          .scaled(256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        m_errLabel->clear();
        updateAvatar();
    }

    void submit() {
        QString displayName = m_nameEdit->text().trimmed();
        displayName.remove(QLatin1Char(':')).remove(QLatin1Char(',')).remove(QLatin1Char('='));
        const QString username = m_userEdit->text().trimmed().toLower();
        const QString hostname = m_hostEdit->text().trimmed().toLower();
        if (displayName.isEmpty() || displayName.size() > 64) {
            m_errLabel->setText(QStringLiteral("Enter a display name (1–64 characters)."));
            return;
        }
        if (!isValidUsername(username)) {
            m_errLabel->setText(QStringLiteral("Enter a valid, non-reserved Linux username (lowercase letters, digits, - or _; max 32 chars)."));
            return;
        }
        if (!isValidHostname(hostname)) {
            m_errLabel->setText(QStringLiteral("Enter a valid computer name (lowercase letters, digits, hyphens)."));
            return;
        }
        const QFileInfo jfi(m_outJson);
        QDir().mkpath(jfi.absolutePath());
        bool savedAvatar = false;
        if (!m_avatarImg.isNull()) {
            QSaveFile avFile(m_outAvatar);
            if (!avFile.open(QIODevice::WriteOnly) || !m_avatarImg.save(&avFile, "PNG") || !avFile.commit()) {
                m_errLabel->setText(QStringLiteral("Failed to write profile picture handoff file."));
                return;
            }
            (void)QFile::setPermissions(m_outAvatar, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            savedAvatar = true;
        } else {
            QFile::remove(m_outAvatar);
        }
        const QJsonObject payload = buildPayload(displayName, username, hostname, savedAvatar);
        QSaveFile jf(m_outJson);
        if (!jf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            m_errLabel->setText(QStringLiteral("Failed to write installer account handoff file."));
            return;
        }
        jf.write(QJsonDocument(payload).toJson(QJsonDocument::Compact));
        if (!jf.commit()) {
            m_errLabel->setText(QStringLiteral("Failed to save installer account handoff file."));
            return;
        }
        (void)QFile::setPermissions(m_outJson, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QApplication::exit(0);
    }
};

}  // namespace

int main(int argc, char** argv) {
    bool verify = false;
    QString outJson = QString::fromLatin1(kHandoffJson);
    QString outAvatar = QString::fromLatin1(kHandoffAvatar);
    for (int i = 1; i < argc; ++i) {
        const std::string a(argv[i]);
        if (a == "--verify") verify = true;
        else if (a == "--out-json" && i + 1 < argc) outJson = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--out-avatar" && i + 1 < argc) outAvatar = QString::fromLocal8Bit(argv[++i]);
    }
    if (verify) {
        const QJsonObject p = buildPayload(QStringLiteral("Test Owner"), QStringLiteral("owner"), QStringLiteral("giri-horizon"), false);
        const bool ok = isValidUsername(QStringLiteral("owner")) &&
                        !isValidUsername(QStringLiteral("root")) &&
                        !isValidUsername(QStringLiteral("giri")) &&
                        isValidHostname(QStringLiteral("giri-horizon")) &&
                        !p.contains(QStringLiteral("password")) &&
                        !p.contains(QStringLiteral("confirm_password")) &&
                        p.value(QStringLiteral("passwordless_local_autologin")).toBool();
        if (!ok) {
            std::cerr << "GIRI_INSTALL_USER_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_INSTALL_USER_NATIVE_OK\n";
        return 0;
    }
    QApplication app(argc, argv);
    (void)kHandoffDir;
    InstallUserWindow win(outJson, outAvatar);
    win.show();
    return app.exec();
}
