/*
 * Giri OS — Native C++20 / Qt6 Windows-Style Multi-User LightDM Greeter
 *
 * Security & Architecture Contract:
 * - Zero username typing required on startup, lock, or switch-user screens.
 * - Real PAM / LightDM / logind integration via liblightdm-gobject-1.
 * - Zero custom password database, zero /etc/shadow access, zero su hacks.
 * - Zero passwords written to logs, CLI args, or disk; transient secret
 *   buffers are wiped immediately after lightdm_greeter_respond().
 * - Circle-free rounded-square identity badges (zero unlock rings/circles).
 * - Full keyboard navigation, accessible labels, Light/Dark themes, and
 *   reduced-effects fallback for Intel HD 2000-class hardware.
 */

#include "LightDmBridge.hpp"
#include "girishell/MultiUserStateMachine.hpp"

extern "C" {
#include "girisys/girisys.h"
}

#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QDateTime>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QRegion>
#include <QScreen>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using girigreeter::LightDmBridge;
using girishell::MultiUserAccount;
using girishell::MultiUserState;
using girishell::MultiUserStateMachine;

namespace {

void secureWipe(std::string& s) {
    if (!s.empty()) {
#if defined(__linux__) && defined(__GLIBC__) && ((__GLIBC__ > 2) || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 25)) && (defined(_DEFAULT_SOURCE) || defined(_GNU_SOURCE))
        ::explicit_bzero(s.data(), s.size());
#else
        volatile char* p = s.data();
        for (std::size_t i = 0; i < s.size(); ++i) {
            p[i] = '\0';
        }
#endif
        s.clear();
    }
}

void applyRoundedWindowMask(QWidget& w, int radiusPx) {
    if (w.width() <= 0 || w.height() <= 0) {
        return;
    }
    QPainterPath path;
    path.addRoundedRect(QRectF(0.0, 0.0, static_cast<qreal>(w.width()), static_cast<qreal>(w.height())),
                        static_cast<qreal>(radiusPx), static_cast<qreal>(radiusPx));
    w.setMask(QRegion(path.toFillPolygon().toPolygon()));
}

QIcon renderAccessibilityIcon(const QColor& fg, int size = 18) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal s = static_cast<qreal>(size);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(fg, std::max(1.5, s * 0.095), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    // Universal accessibility emblem (circle ring + open arms figure)
    p.drawEllipse(QRectF(s * 0.10, s * 0.10, s * 0.80, s * 0.80));
    p.setBrush(fg);
    p.setPen(Qt::NoPen);
    p.drawEllipse(QPointF(s * 0.50, s * 0.30), s * 0.075, s * 0.075);
    p.setPen(QPen(fg, std::max(1.4, s * 0.09), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(QPointF(s * 0.30, s * 0.43), QPointF(s * 0.70, s * 0.43));
    p.drawLine(QPointF(s * 0.50, s * 0.43), QPointF(s * 0.50, s * 0.60));
    p.drawLine(QPointF(s * 0.50, s * 0.60), QPointF(s * 0.37, s * 0.76));
    p.drawLine(QPointF(s * 0.50, s * 0.60), QPointF(s * 0.63, s * 0.76));
    return QIcon(pm);
}

QPixmap renderRoundedSquareAvatar(const MultiUserAccount& acc, int size, bool darkTheme) {
    QPixmap out(size, size);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRectF r(1.0, 1.0, size - 2.0, size - 2.0);
    const qreal rad = size * 0.24;
    QPainterPath clip;
    clip.addRoundedRect(r, rad, rad);

    bool drewImage = false;
    if (!acc.avatarPath.empty()) {
        const QString path = QString::fromStdString(acc.avatarPath);
        QFileInfo fi(path);
        if (fi.exists() && fi.isFile() && !fi.isSymLink() && fi.isReadable()) {
            QImage img(path);
            if (!img.isNull()) {
                QImage scaled = img.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
                const int ox = (scaled.width() - size) / 2;
                const int oy = (scaled.height() - size) / 2;
                p.save();
                p.setClipPath(clip);
                p.drawImage(0, 0, scaled.copy(ox, oy, size, size));
                p.restore();
                drewImage = true;
            }
        }
    }

    if (!drewImage) {
        QLinearGradient grad(r.topLeft(), r.bottomRight());
        grad.setColorAt(0.0, darkTheme ? QColor(14, 165, 233) : QColor(37, 99, 235));
        grad.setColorAt(1.0, darkTheme ? QColor(37, 99, 235) : QColor(6, 182, 212));
        p.fillPath(clip, grad);
        QFont f = p.font();
        f.setFamily(QStringLiteral("Inter"));
        f.setPixelSize(std::max(16, size / 2));
        f.setWeight(QFont::Bold);
        p.setFont(f);
        p.setPen(QColor(255, 255, 255));
        p.drawText(r, Qt::AlignCenter, QString::fromStdString(
            MultiUserStateMachine::formatInitial(acc.displayName, acc.username)));
    }

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(darkTheme ? QColor(56, 189, 248, 175) : QColor(37, 99, 235, 160), 2.0));
    p.drawPath(clip);
    return out;
}

QImage loadWallpaperSource() {
    static QImage s_cachedSource;
    static bool s_loaded = false;
    if (s_loaded) {
        return s_cachedSource;
    }
    s_loaded = true;
    const char* cands[] = {
        "/usr/share/backgrounds/giri-os/wallpaper_001.png",
        "branding/wallpapers/wallpaper_001.png"
    };
    for (const char* path : cands) {
        if (QFileInfo::exists(QString::fromUtf8(path))) {
            QImage wp(QString::fromUtf8(path));
            if (!wp.isNull()) {
                // Keep a bounded 1920-wide copy in RAM so resizeEvent never re-decodes a 4K PNG.
                s_cachedSource = (wp.width() > 1920)
                    ? wp.scaledToWidth(1920, Qt::SmoothTransformation)
                    : wp;
                return s_cachedSource;
            }
        }
    }
    return {};
}

QImage loadBlurredWallpaper(int w, int h, bool reducedEffects) {
    if (w <= 0 || h <= 0) {
        return {};
    }
    const QImage wp = loadWallpaperSource();
    if (wp.isNull()) {
        return {};
    }
    QImage scaled = wp.scaled(w, h, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    QImage cropped = scaled.copy((scaled.width() - w) / 2, (scaled.height() - h) / 2, w, h);
    if (reducedEffects) {
        return cropped;
    }
    // Lightweight downscale soft-blur: HD 2000 safe
    const int sw = std::max(16, w / 12);
    const int sh = std::max(16, h / 12);
    return cropped.scaled(sw, sh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                  .scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

class AccountCardButton final : public QPushButton {
public:
    explicit AccountCardButton(const MultiUserAccount& acc, bool darkTheme, QWidget* parent = nullptr)
        : QPushButton(parent), m_username(acc.username) {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAutoDefault(false);
        setDefault(false);
        setMinimumSize(176, 168);
        setMaximumSize(220, 196);
        setAccessibleName(QString::fromStdString(acc.displayName + " (" + acc.username + ")"));
        setAccessibleDescription(acc.hasActiveSession
            ? QStringLiteral("Account has an active locked session. Press Enter to sign in.")
            : QStringLiteral("Press Enter to sign in with password."));

        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(16, 18, 16, 14);
        lay->setSpacing(8);

        auto* avatar = new QLabel(this);
        avatar->setAlignment(Qt::AlignCenter);
        avatar->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
        avatar->setPixmap(renderRoundedSquareAvatar(acc, 68, darkTheme));
        avatar->setAttribute(Qt::WA_TransparentForMouseEvents);
        lay->addWidget(avatar, 0, Qt::AlignHCenter);

        const QString disp = QString::fromStdString(MultiUserStateMachine::truncateDisplayName(acc.displayName, 22));
        auto* nameLbl = new QLabel(disp, this);
        nameLbl->setAlignment(Qt::AlignCenter);
        nameLbl->setWordWrap(false);
        nameLbl->setToolTip(QString::fromStdString(acc.displayName));
        nameLbl->setStyleSheet(QStringLiteral("background: transparent; border: none; font-size: 14px; font-weight: 700; color: %1;")
            .arg(darkTheme ? QStringLiteral("#F1F5F9") : QStringLiteral("#0F172A")));
        nameLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        lay->addWidget(nameLbl);

        if (acc.disambiguateUsername) {
            auto* uLbl = new QLabel(QStringLiteral("@") + QString::fromStdString(acc.username), this);
            uLbl->setAlignment(Qt::AlignCenter);
            uLbl->setStyleSheet(QStringLiteral("background: transparent; border: none; font-size: 11px; color: %1;")
                .arg(darkTheme ? QStringLiteral("#7DD3FC") : QStringLiteral("#1D4ED8")));
            uLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
            lay->addWidget(uLbl);
        }

        const QString badgeText = acc.accountDisabled ? QStringLiteral("Disabled")
                                : (acc.hasActiveSession ? QStringLiteral("Signed in") : QStringLiteral("Sign in"));
        auto* stLbl = new QLabel(badgeText, this);
        stLbl->setAlignment(Qt::AlignCenter);
        stLbl->setStyleSheet(QStringLiteral("background: transparent; border: none; font-size: 11px; color: %1;")
            .arg(acc.hasActiveSession
                ? (darkTheme ? QStringLiteral("#38BDF8") : QStringLiteral("#0284C7"))
                : (darkTheme ? QStringLiteral("#94A3B8") : QStringLiteral("#475569"))));
        stLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        lay->addWidget(stLbl);
    }

    const std::string& username() const noexcept { return m_username; }

protected:
    void keyPressEvent(QKeyEvent* ev) override {
        if (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter) {
            click();
            return;
        }
        QPushButton::keyPressEvent(ev);
    }

private:
    std::string m_username;
};

class GiriGreeterWindow final : public QWidget {
public:
    explicit GiriGreeterWindow(bool verifyMode = false, bool previewLock = false)
        : QWidget(nullptr)
        , m_verifyMode(verifyMode)
        , m_reducedEffects(qgetenv("GIRI_REDUCED_EFFECTS") == "1") {
        setWindowTitle(QStringLiteral("Giri OS — Sign In"));
        setObjectName(QStringLiteral("GreeterRoot"));
        setFocusPolicy(Qt::StrongFocus);
        if (!verifyMode) {
            setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        }

        if (const QScreen* scr = QApplication::primaryScreen()) {
            setGeometry(scr->geometry());
        } else {
            resize(1280, 800);
        }

        if (!verifyMode && m_bridge.hasLiveBackend()) {
            std::string err;
            girigreeter::BridgeCallbacks cbs;
            cbs.onPrompt = [this](const std::string& text, bool isSecret) { handlePrompt(text, isSecret); };
            cbs.onMessage = [this](const std::string& text, bool isError) { handleMessage(text, isError); };
            cbs.onAuthComplete = [this](bool ok) { handleAuthComplete(ok); };
            cbs.onUsersChanged = [this]() { reloadUsers(); };
            bool connected = false;
            for (int attempt = 0; attempt < 3; ++attempt) {
                err.clear();
                if (m_bridge.connect(cbs, err)) {
                    connected = true;
                    break;
                }
            }
            if (!connected) {
                m_bridgeError = err;
            }
        }

        const bool lockHint = previewLock || m_bridge.isLockHint();
        m_sm = MultiUserStateMachine(lockHint, {});

        buildUi();
        reloadUsers();
        applyTheme();
        syncUiToState();

        m_wipeTimer.setSingleShot(true);
        m_wipeTimer.setInterval(5000);
        QObject::connect(&m_wipeTimer, &QTimer::timeout, this, [this]() {
            secureWipe(m_pendingPassword);
        });

        if (!verifyMode) {
            QObject::connect(&m_clockTimer, &QTimer::timeout, this, [this]() { updateClock(); });
            m_clockTimer.start(1000);
        }
        updateClock();
    }

    ~GiriGreeterWindow() override {
        stopManagedA11yProcesses();
        secureWipe(m_pendingPassword);
    }

    MultiUserStateMachine& stateMachine() noexcept { return m_sm; }
    int topbarItemCount() const noexcept { return m_topbarItemCount; }
    bool isA11yPanelVisible() const noexcept { return m_a11yPanel && m_a11yPanel->isVisible(); }
    bool isOskRunning() const noexcept { return m_oskProc && m_oskProc->state() != QProcess::NotRunning; }
    void setA11yPanelOpen(bool open) {
        if (!m_a11yPanel) return;
        if (open) {
            positionA11yPanel();
            m_a11yPanel->show();
            m_a11yPanel->raise();
            if (m_a11yOskBtn) m_a11yOskBtn->setFocus(Qt::TabFocusReason);
        } else {
            m_a11yPanel->hide();
        }
    }
    void setHighContrastEnabled(bool on) {
        const bool keepPanelFocus = isA11yPanelVisible();
        m_highContrast = on;
        if (m_a11yHcBtn) m_a11yHcBtn->setChecked(on);
        applyTheme();
        rebuildCards();
        if (keepPanelFocus) {
            if (m_a11yPanel) {
                positionA11yPanel();
                m_a11yPanel->raise();
            }
            if (m_a11yHcBtn) m_a11yHcBtn->setFocus(Qt::TabFocusReason);
        } else {
            syncUiToState();
        }
    }
    void setTextScalePct(int pct) {
        m_textScalePct = std::clamp(pct, 100, 150);
        applyTheme();
        if (m_a11yPanel && m_a11yPanel->isVisible()) {
            positionA11yPanel();
        }
    }
    void setPreviewAccounts(std::vector<MultiUserAccount> accounts) {
        m_sm.setAccounts(std::move(accounts));
        rebuildCards();
        syncUiToState();
    }
    void setLightTheme(bool light) {
        m_darkTheme = !light;
        applyTheme();
        rebuildCards();
        syncUiToState();
    }

protected:
    void resizeEvent(QResizeEvent* ev) override {
        QWidget::resizeEvent(ev);
        if (!m_verifyMode) {
            m_bgCache = loadBlurredWallpaper(width(), height(), m_reducedEffects);
        }
        if (m_a11yPanel && m_a11yPanel->isVisible()) {
            positionA11yPanel();
        }
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (m_highContrast) {
            p.fillRect(rect(), QColor(0, 0, 0));
            return;
        }
        if (m_bgCache.isNull() && width() > 0 && height() > 0) {
            m_bgCache = loadBlurredWallpaper(width(), height(), m_reducedEffects);
        }
        if (!m_bgCache.isNull()) {
            p.drawImage(0, 0, m_bgCache);
        } else {
            QLinearGradient grad(0, 0, width(), height());
            if (m_darkTheme) {
                grad.setColorAt(0.0, QColor(5, 8, 17));
                grad.setColorAt(0.55, QColor(10, 19, 38));
                grad.setColorAt(1.0, QColor(4, 9, 20));
            } else {
                grad.setColorAt(0.0, QColor(226, 236, 248));
                grad.setColorAt(1.0, QColor(203, 219, 238));
            }
            p.fillRect(rect(), grad);
        }
        p.fillRect(rect(), m_darkTheme ? QColor(5, 8, 17, 148) : QColor(240, 246, 255, 168));
    }

    void keyPressEvent(QKeyEvent* ev) override {
        if (ev->key() == Qt::Key_Escape) {
            if (m_a11yPanel && m_a11yPanel->isVisible()) {
                m_a11yPanel->hide();
                if (m_a11yBtn) m_a11yBtn->setFocus(Qt::TabFocusReason);
                return;
            }
            if (m_sm.state() == MultiUserState::GreeterPasswordEntry ||
                m_sm.state() == MultiUserState::AuthFailed ||
                m_sm.state() == MultiUserState::ExistingSessionAvailable) {
                cancelAndShowAccounts();
                return;
            }
        }
        if (ev->key() == Qt::Key_Right || ev->key() == Qt::Key_Left) {
            if (m_sm.state() == MultiUserState::GreeterAccountSelect ||
                m_sm.state() == MultiUserState::LockedSwitchUser) {
                if (!m_cardButtons.empty()) {
                    const int delta = (ev->key() == Qt::Key_Right) ? 1 : -1;
                    int idx = 0;
                    for (std::size_t i = 0; i < m_cardButtons.size(); ++i) {
                        if (m_cardButtons[i]->hasFocus()) {
                            idx = static_cast<int>(i);
                            break;
                        }
                    }
                    const int n = static_cast<int>(m_cardButtons.size());
                    const int next = (idx + delta + n) % n;
                    m_cardButtons[static_cast<std::size_t>(next)]->setFocus();
                    return;
                }
            }
        }
        QWidget::keyPressEvent(ev);
    }

private:
    bool m_verifyMode{false};
    bool m_darkTheme{true};
    bool m_highContrast{false};
    int m_textScalePct{100};
    int m_topbarItemCount{0};
    bool m_reducedEffects{false};
    bool m_stickyKeys{false};
    LightDmBridge m_bridge;
    std::string m_bridgeError;
    MultiUserStateMachine m_sm;
    std::string m_pendingPassword;
    QImage m_bgCache;
    QTimer m_clockTimer;
    QTimer m_wipeTimer;

    QPushButton* m_powerBtn{nullptr};
    std::string m_defaultSessionKey;

    // On-demand bottom Accessibility control & floating panel (never auto-opened!)
    QPushButton* m_a11yBtn{nullptr};
    QFrame* m_a11yPanel{nullptr};
    QPushButton* m_a11yOskBtn{nullptr};
    QPushButton* m_a11yOrcaBtn{nullptr};
    QPushButton* m_a11yTtsBtn{nullptr};
    QPushButton* m_a11yMagBtn{nullptr};
    QPushButton* m_a11yHcBtn{nullptr};
    QPushButton* m_a11yStickyBtn{nullptr};
    QPushButton* m_a11yScale100{nullptr};
    QPushButton* m_a11yScale125{nullptr};
    QPushButton* m_a11yScale150{nullptr};
    QLabel* m_a11yStatus{nullptr};
    QProcess* m_oskProc{nullptr};
    QProcess* m_magProc{nullptr};
    QProcess* m_orcaProc{nullptr};
    QProcess* m_ttsProc{nullptr};

    QLabel* m_heroTime{nullptr};
    QLabel* m_heroDate{nullptr};
    QStackedWidget* m_stack{nullptr};

    // Page 0: Account cards
    QWidget* m_accountsPage{nullptr};
    QHBoxLayout* m_cardsRow{nullptr};
    std::vector<AccountCardButton*> m_cardButtons;
    QLabel* m_accountsError{nullptr};

    // Page 1: Selected account password entry (zero username input!)
    QWidget* m_passwordPage{nullptr};
    QLabel* m_selAvatar{nullptr};
    QLabel* m_selName{nullptr};
    QLabel* m_selHandle{nullptr};
    QLineEdit* m_passwordEdit{nullptr};
    QPushButton* m_submitBtn{nullptr};
    QPushButton* m_switchUserBtn{nullptr};
    QLabel* m_pwStatus{nullptr};

    void buildUi() {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(28, 16, 28, 22);
        root->setSpacing(12);

        // Minimal two-element top bar: Giri OS branding (extreme left) and Power button (extreme right).
        auto* top = new QHBoxLayout();
        top->setContentsMargins(0, 0, 0, 0);
        top->setSpacing(0);

        auto* brandWrap = new QWidget(this);
        brandWrap->setObjectName(QStringLiteral("BrandWrap"));
        auto* brandLay = new QHBoxLayout(brandWrap);
        brandLay->setContentsMargins(0, 0, 0, 0);
        brandLay->setSpacing(8);
        auto* logoLbl = new QLabel(brandWrap);
        logoLbl->setFixedSize(22, 22);
        const QString markPath = QFileInfo::exists(QStringLiteral("/usr/share/giri-space/shell/icons/giri-mark.png"))
            ? QStringLiteral("/usr/share/giri-space/shell/icons/giri-mark.png")
            : QStringLiteral("/usr/share/giri-space/icons/giri-mark.png");
        QPixmap logoPm(markPath);
        if (!logoPm.isNull()) {
            logoLbl->setPixmap(logoPm.scaled(22, 22, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        } else {
            QPixmap gen(22, 22);
            gen.fill(Qt::transparent);
            QPainter gp(&gen);
            gp.setRenderHint(QPainter::Antialiasing, true);
            gp.setBrush(QColor(37, 99, 235));
            gp.setPen(Qt::NoPen);
            gp.drawRoundedRect(QRectF(0, 0, 22, 22), 6, 6);
            gp.setPen(Qt::white);
            QFont gf = gp.font();
            gf.setBold(true);
            gf.setPixelSize(13);
            gp.setFont(gf);
            gp.drawText(QRectF(0, 0, 22, 22), Qt::AlignCenter, QStringLiteral("G"));
            logoLbl->setPixmap(gen);
        }
        auto* brandLbl = new QLabel(QStringLiteral("Giri OS"), brandWrap);
        brandLbl->setObjectName(QStringLiteral("Brand"));
        brandLbl->setAccessibleName(QStringLiteral("Giri OS"));
        brandLay->addWidget(logoLbl);
        brandLay->addWidget(brandLbl);

        m_defaultSessionKey = m_bridge.defaultSessionKey();
        if (m_defaultSessionKey.empty()) {
            const auto opts = m_bridge.sessions();
            if (!opts.empty()) {
                m_defaultSessionKey = opts.front().key;
            } else {
                m_defaultSessionKey = "giri-space-modern";
            }
        }

        m_powerBtn = new QPushButton(this);
        m_powerBtn->setObjectName(QStringLiteral("PowerBtn"));
        m_powerBtn->setFixedSize(36, 36);
        m_powerBtn->setCursor(Qt::PointingHandCursor);
        m_powerBtn->setFocusPolicy(Qt::TabFocus);
        m_powerBtn->setToolTip(QStringLiteral("Power"));
        m_powerBtn->setAccessibleName(QStringLiteral("Power options"));
        m_powerBtn->setIconSize(QSize(18, 18));
        updatePowerButtonIcon();
        QObject::connect(m_powerBtn, &QPushButton::clicked, this, [this]() {
            showPowerMenu();
        });

        top->addWidget(brandWrap, 0, Qt::AlignLeft | Qt::AlignVCenter);
        top->addStretch(1);
        top->addWidget(m_powerBtn, 0, Qt::AlignRight | Qt::AlignVCenter);
        m_topbarItemCount = 2;
        root->addLayout(top);

        root->addStretch(1);

        // Hero clock
        m_heroTime = new QLabel(this);
        m_heroTime->setAlignment(Qt::AlignCenter);
        m_heroTime->setObjectName(QStringLiteral("HeroTime"));
        m_heroDate = new QLabel(this);
        m_heroDate->setAlignment(Qt::AlignCenter);
        m_heroDate->setObjectName(QStringLiteral("HeroDate"));
        root->addWidget(m_heroTime);
        root->addWidget(m_heroDate);
        root->addSpacing(16);

        m_stack = new QStackedWidget(this);

        // Page 0: Account cards grid
        m_accountsPage = new QWidget(this);
        auto* accLay = new QVBoxLayout(m_accountsPage);
        accLay->setSpacing(16);
        auto* pickHdr = new QLabel(QStringLiteral("Choose an account to sign in"), m_accountsPage);
        pickHdr->setAlignment(Qt::AlignCenter);
        pickHdr->setObjectName(QStringLiteral("SectionTitle"));
        accLay->addWidget(pickHdr);

        m_cardsRow = new QHBoxLayout();
        m_cardsRow->setSpacing(18);
        m_cardsRow->setAlignment(Qt::AlignCenter);
        accLay->addLayout(m_cardsRow);

        m_accountsError = new QLabel(m_accountsPage);
        m_accountsError->setAlignment(Qt::AlignCenter);
        m_accountsError->setObjectName(QStringLiteral("ErrorText"));
        m_accountsError->setWordWrap(true);
        accLay->addWidget(m_accountsError);
        m_stack->addWidget(m_accountsPage);

        // Page 1: Selected account password-only card
        m_passwordPage = new QWidget(this);
        auto* pwOuter = new QVBoxLayout(m_passwordPage);
        pwOuter->setAlignment(Qt::AlignCenter);

        auto* card = new QWidget(m_passwordPage);
        card->setObjectName(QStringLiteral("GlassCard"));
        card->setFixedWidth(400);
        auto* cLay = new QVBoxLayout(card);
        cLay->setContentsMargins(32, 28, 32, 26);
        cLay->setSpacing(10);

        m_selAvatar = new QLabel(card);
        m_selAvatar->setAlignment(Qt::AlignCenter);
        cLay->addWidget(m_selAvatar, 0, Qt::AlignHCenter);

        m_selName = new QLabel(card);
        m_selName->setAlignment(Qt::AlignCenter);
        m_selName->setObjectName(QStringLiteral("SelectedName"));
        cLay->addWidget(m_selName);

        m_selHandle = new QLabel(card);
        m_selHandle->setAlignment(Qt::AlignCenter);
        m_selHandle->setObjectName(QStringLiteral("MutedText"));
        cLay->addWidget(m_selHandle);

        m_passwordEdit = new QLineEdit(card);
        m_passwordEdit->setEchoMode(QLineEdit::Password);
        m_passwordEdit->setPlaceholderText(QStringLiteral("Enter password"));
        m_passwordEdit->setAccessibleName(QStringLiteral("Account password"));
        m_passwordEdit->setAccessibleDescription(QStringLiteral("Type the password for the selected account and press Enter."));
        m_passwordEdit->setMinimumHeight(42);
        QObject::connect(m_passwordEdit, &QLineEdit::returnPressed, this, [this]() { submitPassword(); });
        cLay->addWidget(m_passwordEdit);

        m_pwStatus = new QLabel(card);
        m_pwStatus->setAlignment(Qt::AlignCenter);
        m_pwStatus->setObjectName(QStringLiteral("ErrorText"));
        m_pwStatus->setWordWrap(true);
        cLay->addWidget(m_pwStatus);

        m_submitBtn = new QPushButton(QStringLiteral("Sign In"), card);
        m_submitBtn->setObjectName(QStringLiteral("PrimaryBtn"));
        m_submitBtn->setMinimumHeight(40);
        QObject::connect(m_submitBtn, &QPushButton::clicked, this, [this]() { submitPassword(); });
        cLay->addWidget(m_submitBtn);

        m_switchUserBtn = new QPushButton(QStringLiteral("Switch user"), card);
        m_switchUserBtn->setObjectName(QStringLiteral("SecondaryBtn"));
        m_switchUserBtn->setMinimumHeight(36);
        QObject::connect(m_switchUserBtn, &QPushButton::clicked, this, [this]() { cancelAndShowAccounts(); });
        cLay->addWidget(m_switchUserBtn);

        pwOuter->addWidget(card);
        m_stack->addWidget(m_passwordPage);

        root->addWidget(m_stack);
        root->addStretch(2);

        // Bottom row: matching spacer (left), centered official tagline pill, on-demand Accessibility button (right).
        auto* bottom = new QHBoxLayout();
        bottom->setContentsMargins(0, 0, 0, 0);
        bottom->setSpacing(12);

        m_a11yBtn = new QPushButton(QStringLiteral("Accessibility"), this);
        m_a11yBtn->setObjectName(QStringLiteral("A11yBtn"));
        m_a11yBtn->setCursor(Qt::PointingHandCursor);
        m_a11yBtn->setFocusPolicy(Qt::TabFocus);
        m_a11yBtn->setMinimumHeight(34);
        m_a11yBtn->setMinimumWidth(134);
        m_a11yBtn->setIconSize(QSize(16, 16));
        m_a11yBtn->setAccessibleName(QStringLiteral("Accessibility options"));
        m_a11yBtn->setAccessibleDescription(QStringLiteral("Open accessibility tools on demand. Keyboard does not open automatically."));
        m_a11yBtn->setToolTip(QStringLiteral("Accessibility options"));
        QObject::connect(m_a11yBtn, &QPushButton::clicked, this, [this]() {
            setA11yPanelOpen(!isA11yPanelVisible());
        });

        auto* leftBalance = new QWidget(this);
        leftBalance->setFixedWidth(134);
        leftBalance->setAttribute(Qt::WA_TransparentForMouseEvents);

        auto* foot = new QLabel(QStringLiteral("Giri OS  •  A new way to experience computing."), this);
        foot->setAlignment(Qt::AlignCenter);
        foot->setObjectName(QStringLiteral("FooterPill"));

        bottom->addWidget(leftBalance, 0, Qt::AlignLeft | Qt::AlignVCenter);
        bottom->addStretch(1);
        bottom->addWidget(foot, 0, Qt::AlignCenter);
        bottom->addStretch(1);
        bottom->addWidget(m_a11yBtn, 0, Qt::AlignRight | Qt::AlignVCenter);
        root->addLayout(bottom);

        buildA11yPanel();
    }

    void buildA11yPanel() {
        m_a11yPanel = new QFrame(this);
        m_a11yPanel->setObjectName(QStringLiteral("A11yPanel"));
        m_a11yPanel->setFixedWidth(332);
        m_a11yPanel->setAccessibleName(QStringLiteral("Accessibility panel"));
        m_a11yPanel->setAccessibleDescription(QStringLiteral("Choose accessibility tools. Press Escape to close."));

        auto* lay = new QVBoxLayout(m_a11yPanel);
        lay->setContentsMargins(16, 14, 16, 14);
        lay->setSpacing(8);

        auto* hdrRow = new QHBoxLayout();
        auto* hdr = new QLabel(QStringLiteral("Accessibility"), m_a11yPanel);
        hdr->setObjectName(QStringLiteral("A11yTitle"));
        auto* closeBtn = new QPushButton(QStringLiteral("Close"), m_a11yPanel);
        closeBtn->setObjectName(QStringLiteral("SecondaryBtn"));
        closeBtn->setFocusPolicy(Qt::TabFocus);
        closeBtn->setAccessibleName(QStringLiteral("Close accessibility panel"));
        closeBtn->setFixedHeight(28);
        QObject::connect(closeBtn, &QPushButton::clicked, this, [this]() {
            setA11yPanelOpen(false);
            if (m_a11yBtn) m_a11yBtn->setFocus(Qt::TabFocusReason);
        });
        hdrRow->addWidget(hdr);
        hdrRow->addStretch(1);
        hdrRow->addWidget(closeBtn);
        lay->addLayout(hdrRow);

        const QString oskBin = QStandardPaths::findExecutable(QStringLiteral("giri-osk-native"));
        const QString orcaBin = QStandardPaths::findExecutable(QStringLiteral("orca"));
        const QString spdBin = QStandardPaths::findExecutable(QStringLiteral("spd-say"));

        auto makeToggle = [&](const QString& label, const QString& accName, const QString& accDesc) {
            auto* b = new QPushButton(label, m_a11yPanel);
            b->setObjectName(QStringLiteral("A11yItem"));
            b->setCheckable(true);
            b->setCursor(Qt::PointingHandCursor);
            b->setFocusPolicy(Qt::TabFocus);
            b->setMinimumHeight(34);
            b->setAccessibleName(accName);
            b->setAccessibleDescription(accDesc);
            return b;
        };

        m_a11yOskBtn = makeToggle(
            oskBin.isEmpty() ? QStringLiteral("On-Screen Keyboard (Unavailable)") : QStringLiteral("On-Screen Keyboard"),
            QStringLiteral("On-Screen Keyboard"),
            QStringLiteral("Show or hide the non-focus-stealing keyboard on demand."));
        m_a11yOskBtn->setEnabled(!oskBin.isEmpty());
        QObject::connect(m_a11yOskBtn, &QPushButton::toggled, this, [this, oskBin](bool on) {
            QStringList args;
            if (m_highContrast) args << QStringLiteral("--high-contrast");
            else if (!m_darkTheme) args << QStringLiteral("--light");
            toggleManagedProcess(m_oskProc, oskBin, args, on, QStringLiteral("On-Screen Keyboard"));
        });
        lay->addWidget(m_a11yOskBtn);

        m_a11yOrcaBtn = makeToggle(
            orcaBin.isEmpty() ? QStringLiteral("Screen Reader (Orca not installed)") : QStringLiteral("Screen Reader (Orca)"),
            QStringLiteral("Screen Reader"),
            QStringLiteral("Start or stop the Orca AT-SPI2 screen reader."));
        m_a11yOrcaBtn->setEnabled(!orcaBin.isEmpty());
        QObject::connect(m_a11yOrcaBtn, &QPushButton::toggled, this, [this, orcaBin](bool on) {
            toggleManagedProcess(m_orcaProc, orcaBin, {QStringLiteral("--replace")}, on, QStringLiteral("Orca Screen Reader"));
        });
        lay->addWidget(m_a11yOrcaBtn);

        m_a11yTtsBtn = new QPushButton(
            spdBin.isEmpty() ? QStringLiteral("Read Screen Prompt (Unavailable)") : QStringLiteral("Read Screen Prompt (TTS)"),
            m_a11yPanel);
        m_a11yTtsBtn->setObjectName(QStringLiteral("A11yItem"));
        m_a11yTtsBtn->setCursor(Qt::PointingHandCursor);
        m_a11yTtsBtn->setFocusPolicy(Qt::TabFocus);
        m_a11yTtsBtn->setMinimumHeight(34);
        m_a11yTtsBtn->setEnabled(!spdBin.isEmpty());
        m_a11yTtsBtn->setAccessibleName(QStringLiteral("Text-to-speech read prompt"));
        m_a11yTtsBtn->setAccessibleDescription(QStringLiteral("Speaks the sign-in screen guidance without reading password input."));
        QObject::connect(m_a11yTtsBtn, &QPushButton::clicked, this, [this, spdBin]() {
            speakSafePrompt(spdBin);
        });
        lay->addWidget(m_a11yTtsBtn);

        m_a11yMagBtn = makeToggle(
            oskBin.isEmpty() ? QStringLiteral("Screen Magnifier (Unavailable)") : QStringLiteral("Screen Magnifier (200%)"),
            QStringLiteral("Screen Magnifier"),
            QStringLiteral("Show or hide the 200 percent screen zoom lens."));
        m_a11yMagBtn->setEnabled(!oskBin.isEmpty());
        QObject::connect(m_a11yMagBtn, &QPushButton::toggled, this, [this, oskBin](bool on) {
            toggleManagedProcess(m_magProc, oskBin, {QStringLiteral("--magnifier"), QStringLiteral("--zoom"), QStringLiteral("200")}, on, QStringLiteral("Screen Magnifier"));
        });
        lay->addWidget(m_a11yMagBtn);

        m_a11yHcBtn = makeToggle(
            QStringLiteral("High Contrast"),
            QStringLiteral("High Contrast mode"),
            QStringLiteral("Switch sign-in screen to black background, white text, and yellow focus outlines."));
        QObject::connect(m_a11yHcBtn, &QPushButton::toggled, this, [this](bool on) {
            setHighContrastEnabled(on);
            if (m_a11yStatus) {
                m_a11yStatus->setText(on ? QStringLiteral("High Contrast enabled.") : QStringLiteral("Standard theme restored."));
            }
        });
        lay->addWidget(m_a11yHcBtn);

        auto* scaleRow = new QHBoxLayout();
        scaleRow->setSpacing(6);
        auto* scaleLbl = new QLabel(QStringLiteral("Text Size:"), m_a11yPanel);
        scaleLbl->setObjectName(QStringLiteral("MutedText"));
        scaleRow->addWidget(scaleLbl);
        auto* grp = new QButtonGroup(m_a11yPanel);
        grp->setExclusive(true);
        auto makeScaleBtn = [&](const QString& txt, int pct) {
            auto* b = new QPushButton(txt, m_a11yPanel);
            b->setObjectName(QStringLiteral("A11yScale"));
            b->setCheckable(true);
            b->setChecked(pct == 100);
            b->setFixedHeight(30);
            b->setFocusPolicy(Qt::TabFocus);
            b->setAccessibleName(QStringLiteral("Text scale %1 percent").arg(pct));
            grp->addButton(b, pct);
            QObject::connect(b, &QPushButton::clicked, this, [this, pct]() {
                setTextScalePct(pct);
                if (m_a11yStatus) {
                    m_a11yStatus->setText(QStringLiteral("Text scaling set to %1%.").arg(pct));
                }
            });
            return b;
        };
        m_a11yScale100 = makeScaleBtn(QStringLiteral("100%"), 100);
        m_a11yScale125 = makeScaleBtn(QStringLiteral("125%"), 125);
        m_a11yScale150 = makeScaleBtn(QStringLiteral("150%"), 150);
        scaleRow->addWidget(m_a11yScale100, 1);
        scaleRow->addWidget(m_a11yScale125, 1);
        scaleRow->addWidget(m_a11yScale150, 1);
        lay->addLayout(scaleRow);

        m_a11yStickyBtn = makeToggle(
            QStringLiteral("Sticky Keys (Keyboard Nav)"),
            QStringLiteral("Sticky Keys"),
            QStringLiteral("Allow modifier keys to be pressed one at a time via XKB."));
        QObject::connect(m_a11yStickyBtn, &QPushButton::toggled, this, [this](bool on) {
            m_stickyKeys = on;
            if (!m_verifyMode) {
                giri_sys_a11y_xkb_t xkb{};
                xkb.sticky_keys = on;
                (void)giri_sys_apply_a11y_xkb(&xkb);
            }
            if (m_a11yStatus) {
                m_a11yStatus->setText(on ? QStringLiteral("Sticky Keys requested (XKB).") : QStringLiteral("Sticky Keys disabled."));
            }
        });
        lay->addWidget(m_a11yStickyBtn);

        auto* navHint = new QLabel(QStringLiteral("Keyboard: Tab / Shift+Tab • Arrows • Enter • Esc"), m_a11yPanel);
        navHint->setObjectName(QStringLiteral("MutedText"));
        navHint->setWordWrap(true);
        lay->addWidget(navHint);

        m_a11yStatus = new QLabel(QStringLiteral("Tools open only when requested."), m_a11yPanel);
        m_a11yStatus->setObjectName(QStringLiteral("MutedText"));
        m_a11yStatus->setWordWrap(true);
        lay->addWidget(m_a11yStatus);

        m_a11yPanel->hide();
    }

    void positionA11yPanel() {
        if (!m_a11yPanel || !m_a11yBtn) return;
        if (layout()) {
            layout()->activate();
        }
        m_a11yPanel->adjustSize();
        const QPoint btnPos = m_a11yBtn->mapTo(this, QPoint(m_a11yBtn->width(), 0));
        const int px = std::clamp(btnPos.x() - m_a11yPanel->width(), 16, std::max(16, width() - m_a11yPanel->width() - 16));
        const int py = std::clamp(btnPos.y() - m_a11yPanel->height() - 10, 60, std::max(60, height() - m_a11yPanel->height() - 56));
        m_a11yPanel->move(px, py);
    }

    void stopProcess(QProcess*& proc) {
        if (!proc) return;
        if (proc->state() != QProcess::NotRunning) {
            proc->terminate();
            if (!proc->waitForFinished(500)) {
                proc->kill();
                (void)proc->waitForFinished(200);
            }
        }
        delete proc;
        proc = nullptr;
    }

    void stopManagedA11yProcesses() {
        stopProcess(m_oskProc);
        stopProcess(m_magProc);
        stopProcess(m_orcaProc);
        stopProcess(m_ttsProc);
    }

    void toggleManagedProcess(QProcess*& proc, const QString& bin, const QStringList& args, bool on, const QString& label) {
        if (m_verifyMode) {
            if (m_a11yStatus) m_a11yStatus->setText(label + (on ? QStringLiteral(" enabled (verify).") : QStringLiteral(" stopped.")));
            return;
        }
        if (!on) {
            stopProcess(proc);
            if (m_a11yStatus) m_a11yStatus->setText(label + QStringLiteral(" closed."));
            return;
        }
        if (bin.isEmpty()) {
            if (m_a11yStatus) m_a11yStatus->setText(label + QStringLiteral(" is not installed."));
            return;
        }
        stopProcess(proc);
        proc = new QProcess(this);
        proc->start(bin, args);
        if (!proc->waitForStarted(800)) {
            stopProcess(proc);
            if (m_a11yStatus) m_a11yStatus->setText(label + QStringLiteral(" failed to start."));
            return;
        }
        if (m_a11yStatus) m_a11yStatus->setText(label + QStringLiteral(" active."));
    }

    void speakSafePrompt(const QString& spdBin) {
        if (spdBin.isEmpty() || m_verifyMode) return;
        stopProcess(m_ttsProc);
        const QString msg = (m_stack && m_stack->currentIndex() == 1)
            ? QStringLiteral("Enter your password to unlock or sign in to Giri OS. Press Escape to switch user.")
            : QStringLiteral("Giri OS sign in screen. Use arrow keys or Tab to select an account, then press Enter.");
        m_ttsProc = new QProcess(this);
        m_ttsProc->start(spdBin, {msg});
        if (m_a11yStatus) {
            m_a11yStatus->setText(m_ttsProc->waitForStarted(400)
                ? QStringLiteral("Speaking screen guidance via Speech Dispatcher.")
                : QStringLiteral("Speech Dispatcher could not start."));
        }
    }

    void applyTheme() {
        const auto sc = [this](int px) { return std::max(10, (px * m_textScalePct) / 100); };
        if (m_highContrast) {
            setStyleSheet(QStringLiteral(
                "QLabel { color: #FFFFFF; background: transparent; }"
                "QLabel#Brand { font-size: %1px; font-weight: 800; color: #FFFF00; }"
                "QLabel#HeroTime { font-size: %2px; font-weight: 800; color: #FFFFFF; }"
                "QLabel#HeroDate { font-size: %3px; color: #FFFFFF; }"
                "QLabel#SectionTitle { font-size: %4px; font-weight: 700; color: #FFFFFF; }"
                "QLabel#SelectedName { font-size: %5px; font-weight: 800; color: #FFFFFF; }"
                "QLabel#MutedText { font-size: %6px; color: #F1F5F9; }"
                "QLabel#ErrorText { font-size: %6px; font-weight: 700; color: #FFFF00; }"
                "QLabel#FooterPill { background: #000000; color: #FFFFFF; border: 2px solid #FFFFFF; border-radius: 12px; padding: 5px 16px; font-size: %6px; }"
                "QWidget#GlassCard, QFrame#A11yPanel { background: #000000; border: 2px solid #FFFFFF; border-radius: 16px; }"
                "QLabel#A11yTitle { font-size: %4px; font-weight: 800; color: #FFFF00; }"
                "QPushButton { background: #000000; color: #FFFFFF; border: 2px solid #FFFFFF; border-radius: 10px; padding: 6px 12px; font-size: %7px; font-weight: 700; outline: none; }"
                "QPushButton:hover, QPushButton:focus { background: #1A1A00; border: 3px solid #FFFF00; color: #FFFF00; outline: none; }"
                "QPushButton:checked { background: #FFFF00; color: #000000; border: 2px solid #FFFF00; }"
                "QPushButton:disabled { color: #888888; border-color: #666666; }"
                "QPushButton#PowerBtn { border-radius: 18px; padding: 0px; }"
                "QPushButton#A11yBtn { border-radius: 16px; padding: 4px 12px; }"
                "QMenu { background: #000000; color: #FFFFFF; border: 2px solid #FFFFFF; border-radius: 10px; padding: 6px; }"
                "QMenu::item { padding: 7px 16px; border-radius: 6px; font-size: %7px; }"
                "QMenu::item:selected { background: #FFFF00; color: #000000; }"
                "QPushButton#PrimaryBtn { background: #FFFF00; color: #000000; border: 2px solid #FFFFFF; font-weight: 800; }"
                "QPushButton#PrimaryBtn:hover, QPushButton#PrimaryBtn:focus { background: #FFFFFF; color: #000000; border: 3px solid #FFFF00; }"
                "QLineEdit { background: #000000; color: #FFFFFF; border: 2px solid #FFFFFF; border-radius: 10px; padding: 0 14px; font-size: %4px; }"
                "QLineEdit:focus { border: 3px solid #FFFF00; }")
                .arg(sc(14)).arg(sc(64)).arg(sc(17)).arg(sc(16)).arg(sc(20)).arg(sc(12)).arg(sc(13)));
        } else if (m_darkTheme) {
            setStyleSheet(QStringLiteral(
                "QLabel { color: #F1F5F9; background: transparent; }"
                "QLabel#Brand { font-size: %1px; font-weight: 800; color: #38BDF8; }"
                "QLabel#TopText { font-size: %6px; font-weight: 600; color: #E2E8F0; }"
                "QLabel#HeroTime { font-size: %2px; font-weight: 700; color: #F8FAFC; }"
                "QLabel#HeroDate { font-size: %3px; color: #CBD5E1; }"
                "QLabel#SectionTitle { font-size: %4px; font-weight: 600; color: #E2E8F0; }"
                "QLabel#SelectedName { font-size: %5px; font-weight: 700; color: #F8FAFC; }"
                "QLabel#MutedText { font-size: %6px; color: #94A3B8; }"
                "QLabel#ErrorText { font-size: %6px; font-weight: 600; color: #FCA5A5; }"
                "QLabel#FooterPill { background: rgba(5,8,17,165); color: #CBD5E1; border-radius: 12px; padding: 5px 16px; font-size: %6px; }"
                "QWidget#GlassCard, QFrame#A11yPanel { background: rgba(10,17,34,232); border: 1px solid rgba(56,189,248,125); border-radius: 18px; }"
                "QLabel#A11yTitle { font-size: %4px; font-weight: 700; color: #38BDF8; }"
                "QPushButton { background: rgba(15,25,48,215); color: #F1F5F9; border: 1px solid rgba(148,163,184,75); border-radius: 12px; padding: 6px 12px; font-size: %7px; font-weight: 600; outline: none; }"
                "QPushButton:hover, QPushButton:focus { background: rgba(24,45,86,238); border: 2px solid #38BDF8; outline: none; }"
                "QPushButton:checked { background: #2563EB; color: #FFFFFF; border: 1px solid #38BDF8; }"
                "QPushButton:disabled { color: #64748B; border-color: rgba(100,116,139,60); }"
                "QPushButton#PowerBtn { background: rgba(15,25,48,185); border: 1px solid rgba(148,163,184,80); border-radius: 18px; padding: 0px; }"
                "QPushButton#PowerBtn:hover, QPushButton#PowerBtn:focus { background: rgba(24,45,86,235); border: 2px solid #38BDF8; }"
                "QPushButton#A11yBtn { background: rgba(15,25,48,200); border: 1px solid rgba(148,163,184,85); border-radius: 16px; padding: 4px 12px; font-size: %6px; }"
                "QPushButton#A11yBtn:hover, QPushButton#A11yBtn:focus { background: rgba(24,45,86,235); border: 2px solid #38BDF8; }"
                "QPushButton#A11yItem { text-align: left; border-radius: 10px; padding: 6px 12px; }"
                "QPushButton#A11yScale { border-radius: 8px; padding: 2px 6px; font-size: %6px; }"
                "QMenu { background: #0B1426; color: #F1F5F9; border: 1px solid rgba(56,189,248,130); border-radius: 10px; padding: 6px; }"
                "QMenu::item { padding: 7px 16px; border-radius: 6px; font-size: %7px; }"
                "QMenu::item:selected { background: #2563EB; color: #FFFFFF; }"
                "QMenu::item:disabled { color: #64748B; }"
                "QPushButton#PrimaryBtn { background: #2563EB; border: 1px solid #38BDF8; color: #FFFFFF; border-radius: 12px; font-weight: 700; outline: none; }"
                "QPushButton#PrimaryBtn:hover, QPushButton#PrimaryBtn:focus { background: #1D4ED8; border: 2px solid #7DD3FC; }"
                "QPushButton#PrimaryBtn:disabled { background: #1E293B; color: #64748B; border-color: #334155; }"
                "QPushButton#SecondaryBtn { background: transparent; border: 1px solid rgba(148,163,184,85); color: #E2E8F0; border-radius: 12px; outline: none; }"
                "QPushButton#SecondaryBtn:hover, QPushButton#SecondaryBtn:focus { background: rgba(24,45,86,180); border: 2px solid #38BDF8; }"
                "QLineEdit { background: rgba(13,22,41,235); color: #F8FAFC; border: 1px solid rgba(56,189,248,120); border-radius: 12px; padding: 0 14px; font-size: %4px; }"
                "QLineEdit:focus { border: 2px solid #38BDF8; }")
                .arg(sc(14)).arg(sc(64)).arg(sc(17)).arg(sc(18)).arg(sc(20)).arg(sc(12)).arg(sc(13)));
        } else {
            setStyleSheet(QStringLiteral(
                "QLabel { color: #0F172A; background: transparent; }"
                "QLabel#Brand { font-size: %1px; font-weight: 800; color: #1D4ED8; }"
                "QLabel#TopText { font-size: %6px; font-weight: 600; color: #0F172A; }"
                "QLabel#HeroTime { font-size: %2px; font-weight: 700; color: #0F172A; }"
                "QLabel#HeroDate { font-size: %3px; color: #334155; }"
                "QLabel#SectionTitle { font-size: %4px; font-weight: 600; color: #0F172A; }"
                "QLabel#SelectedName { font-size: %5px; font-weight: 700; color: #0F172A; }"
                "QLabel#MutedText { font-size: %6px; color: #475569; }"
                "QLabel#ErrorText { font-size: %6px; font-weight: 600; color: #B91C1C; }"
                "QLabel#FooterPill { background: rgba(255,255,255,205); color: #334155; border-radius: 12px; padding: 5px 16px; font-size: %6px; }"
                "QWidget#GlassCard, QFrame#A11yPanel { background: rgba(255,255,255,238); border: 1px solid rgba(37,99,235,110); border-radius: 18px; }"
                "QLabel#A11yTitle { font-size: %4px; font-weight: 700; color: #1D4ED8; }"
                "QPushButton { background: rgba(255,255,255,220); color: #0F172A; border: 1px solid rgba(15,23,42,40); border-radius: 12px; padding: 6px 12px; font-size: %7px; font-weight: 600; outline: none; }"
                "QPushButton:hover, QPushButton:focus { background: #E0F2FE; border: 2px solid #2563EB; outline: none; }"
                "QPushButton:checked { background: #2563EB; color: #FFFFFF; border: 1px solid #1D4ED8; }"
                "QPushButton:disabled { color: #94A3B8; border-color: #CBD5E1; }"
                "QPushButton#PowerBtn { background: rgba(255,255,255,205); border: 1px solid rgba(15,23,42,45); border-radius: 18px; padding: 0px; }"
                "QPushButton#PowerBtn:hover, QPushButton#PowerBtn:focus { background: #E0F2FE; border: 2px solid #2563EB; }"
                "QPushButton#A11yBtn { background: rgba(255,255,255,220); border: 1px solid rgba(15,23,42,45); border-radius: 16px; padding: 4px 12px; font-size: %6px; }"
                "QPushButton#A11yBtn:hover, QPushButton#A11yBtn:focus { background: #E0F2FE; border: 2px solid #2563EB; }"
                "QPushButton#A11yItem { text-align: left; border-radius: 10px; padding: 6px 12px; }"
                "QPushButton#A11yScale { border-radius: 8px; padding: 2px 6px; font-size: %6px; }"
                "QMenu { background: #FFFFFF; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 10px; padding: 6px; }"
                "QMenu::item { padding: 7px 16px; border-radius: 6px; font-size: %7px; }"
                "QMenu::item:selected { background: #2563EB; color: #FFFFFF; }"
                "QMenu::item:disabled { color: #94A3B8; }"
                "QPushButton#PrimaryBtn { background: #2563EB; border: 1px solid #1D4ED8; color: #FFFFFF; border-radius: 12px; font-weight: 700; outline: none; }"
                "QPushButton#PrimaryBtn:hover, QPushButton#PrimaryBtn:focus { background: #1D4ED8; border: 2px solid #0F172A; }"
                "QPushButton#PrimaryBtn:disabled { background: #CBD5E1; color: #64748B; border-color: #94A3B8; }"
                "QPushButton#SecondaryBtn { background: transparent; border: 1px solid rgba(15,23,42,60); color: #0F172A; border-radius: 12px; outline: none; }"
                "QPushButton#SecondaryBtn:hover, QPushButton#SecondaryBtn:focus { background: #E0F2FE; border: 2px solid #2563EB; }"
                "QLineEdit { background: #FFFFFF; color: #0F172A; border: 1px solid #94A3B8; border-radius: 12px; padding: 0 14px; font-size: %4px; }"
                "QLineEdit:focus { border: 2px solid #2563EB; }")
                .arg(sc(14)).arg(sc(64)).arg(sc(17)).arg(sc(18)).arg(sc(20)).arg(sc(12)).arg(sc(13)));
        }
        updatePowerButtonIcon();
        if (m_a11yBtn) {
            const QColor icFg = m_highContrast ? QColor(255, 255, 0) : (m_darkTheme ? QColor(241, 245, 249) : QColor(15, 23, 42));
            m_a11yBtn->setIcon(renderAccessibilityIcon(icFg, 16));
        }
        update();
    }

    void updatePowerButtonIcon() {
        if (!m_powerBtn) {
            return;
        }
        QPixmap pm(24, 24);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QColor fg = m_highContrast ? QColor(255, 255, 0) : (m_darkTheme ? QColor(241, 245, 249) : QColor(15, 23, 42));
        QPen pen(fg, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.drawArc(QRectF(4.5, 5.0, 15.0, 15.0), 130 * 16, 280 * 16);
        p.drawLine(QPointF(12.0, 3.0), QPointF(12.0, 11.2));
        m_powerBtn->setIcon(QIcon(pm));
    }

    void showPowerMenu() {
        QMenu menu(m_powerBtn);
        menu.setAccessibleName(QStringLiteral("Power menu"));
        if (m_bridge.canSuspend()) {
            auto* actSuspend = menu.addAction(QStringLiteral("Suspend"));
            QObject::connect(actSuspend, &QAction::triggered, this, [this]() {
                std::string err;
                if (!m_bridge.suspend(err)) {
                    showError(QString::fromStdString(err));
                }
            });
            menu.addSeparator();
        }
        auto* actRestart = menu.addAction(QStringLiteral("Restart"));
        actRestart->setEnabled(m_bridge.canRestart());
        QObject::connect(actRestart, &QAction::triggered, this, [this]() {
            if (QMessageBox::question(this, QStringLiteral("Restart Computer"),
                                      QStringLiteral("Restart this computer now?"),
                                      QMessageBox::Yes | QMessageBox::No,
                                      QMessageBox::No) != QMessageBox::Yes) {
                return;
            }
            std::string err;
            if (!m_bridge.restart(err)) {
                showError(QString::fromStdString(err));
            }
        });
        auto* actShutdown = menu.addAction(QStringLiteral("Shut Down"));
        actShutdown->setEnabled(m_bridge.canShutdown());
        QObject::connect(actShutdown, &QAction::triggered, this, [this]() {
            if (QMessageBox::question(this, QStringLiteral("Shut Down Computer"),
                                      QStringLiteral("Shut down this computer now?"),
                                      QMessageBox::Yes | QMessageBox::No,
                                      QMessageBox::No) != QMessageBox::Yes) {
                return;
            }
            std::string err;
            if (!m_bridge.shutdown(err)) {
                showError(QString::fromStdString(err));
            }
        });
        const QPoint belowRight = m_powerBtn->mapToGlobal(QPoint(m_powerBtn->width(), m_powerBtn->height() + 6));
        menu.ensurePolished();
        menu.adjustSize();
        const QSize hint = menu.sizeHint();
        menu.resize(hint);
        // Clip outer corner triangles cleanly on LightDM's uncomposited root X server.
        applyRoundedWindowMask(menu, 10);
        menu.exec(QPoint(std::max(8, belowRight.x() - hint.width()), belowRight.y()));
    }

    void updateClock() {
        const QDateTime now = QDateTime::currentDateTime();
        m_heroTime->setText(now.toString(QStringLiteral("HH:mm")));
        m_heroDate->setText(now.toString(QStringLiteral("dddd, MMMM d")));
    }

    void reloadUsers() {
        m_sm.setAccounts(m_bridge.users());
        rebuildCards();
        syncUiToState();
    }

    void rebuildCards() {
        m_cardButtons.clear();
        while (QLayoutItem* item = m_cardsRow->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        const auto& accs = m_sm.accounts();
        if (accs.empty()) {
            auto* empty = new QLabel(QStringLiteral("No eligible local human accounts available."), m_accountsPage);
            empty->setObjectName(QStringLiteral("MutedText"));
            m_cardsRow->addWidget(empty);
            return;
        }
        for (const auto& acc : accs) {
            auto* btn = new AccountCardButton(acc, m_darkTheme, m_accountsPage);
            btn->setEnabled(!acc.accountDisabled);
            const std::string uname = acc.username;
            QObject::connect(btn, &QPushButton::clicked, this, [this, uname]() {
                const auto res = m_sm.selectAccount(uname);
                if (!res.accepted) {
                    showError(QString::fromStdString(res.reason));
                } else {
                    m_bridge.cancelAuthentication();
                    secureWipe(m_pendingPassword);
                    m_passwordEdit->clear();
                    syncUiToState();
                }
            });
            m_cardsRow->addWidget(btn);
            m_cardButtons.push_back(btn);
        }
    }

    void syncUiToState() {
        const MultiUserState st = m_sm.state();
        if (st == MultiUserState::GreeterAccountSelect || st == MultiUserState::LockedSwitchUser) {
            m_stack->setCurrentIndex(0);
            m_accountsError->setText(QString::fromStdString(m_sm.lastError().empty() ? m_bridgeError : m_sm.lastError()));
            if (!m_cardButtons.empty()) {
                m_cardButtons[0]->setFocus();
            }
            return;
        }

        m_stack->setCurrentIndex(1);
        const MultiUserAccount* acc = m_sm.selectedAccount();
        if (acc) {
            m_selAvatar->setPixmap(renderRoundedSquareAvatar(*acc, 84, m_darkTheme));
            m_selName->setText(QString::fromStdString(MultiUserStateMachine::truncateDisplayName(acc->displayName, 28)));
            m_selName->setToolTip(QString::fromStdString(acc->displayName));
            const QString roleNote = (st == MultiUserState::LockedCurrent || acc->hasActiveSession)
                ? QStringLiteral("@%1 • Session locked").arg(QString::fromStdString(acc->username))
                : QStringLiteral("@%1").arg(QString::fromStdString(acc->username));
            m_selHandle->setText(roleNote);
        }

        const bool busy = (st == MultiUserState::AuthInProgress ||
                           st == MultiUserState::StartingNewSession ||
                           st == MultiUserState::SwitchingSession);
        m_passwordEdit->setEnabled(!busy && m_bridge.isConnected());
        m_submitBtn->setEnabled(!busy && m_bridge.isConnected());
        m_submitBtn->setText((st == MultiUserState::LockedCurrent || st == MultiUserState::ExistingSessionAvailable)
            ? QStringLiteral("Unlock") : QStringLiteral("Sign In"));
        m_switchUserBtn->setVisible(m_sm.showSwitchUserAction());
        m_switchUserBtn->setEnabled(!busy);

        if (!m_bridge.isConnected() && !m_verifyMode) {
            m_pwStatus->setText(m_bridgeError.empty()
                ? QStringLiteral("LightDM daemon unavailable — authentication disabled.")
                : QString::fromStdString(m_bridgeError));
        } else if (busy) {
            m_pwStatus->setText(QStringLiteral("Authenticating via PAM…"));
        } else {
            m_pwStatus->setText(QString::fromStdString(m_sm.lastError()));
        }

        if (!busy && m_passwordEdit->isEnabled()) {
            m_passwordEdit->setFocus(Qt::OtherFocusReason);
            QTimer::singleShot(0, this, [this]() {
                if (m_stack->currentIndex() == 1 && m_passwordEdit->isEnabled()) {
                    m_passwordEdit->setFocus(Qt::OtherFocusReason);
                }
            });
        }
    }

    void showError(const QString& msg) {
        if (m_stack->currentIndex() == 0) {
            m_accountsError->setText(msg);
        } else {
            m_pwStatus->setText(msg);
        }
    }

    void cancelAndShowAccounts() {
        m_bridge.cancelAuthentication();
        secureWipe(m_pendingPassword);
        m_wipeTimer.stop();
        m_passwordEdit->clear();
        if (m_sm.state() == MultiUserState::LockedCurrent) {
            (void)m_sm.openSwitchUser();
        } else {
            (void)m_sm.backToAccountList();
        }
        syncUiToState();
    }

    void submitPassword() {
        if (!m_bridge.isConnected()) {
            showError(QStringLiteral("LightDM daemon is not connected."));
            return;
        }
        const auto tr = m_sm.beginAuthentication();
        if (!tr.accepted) {
            showError(QString::fromStdString(tr.reason));
            return;
        }
        // Hold password transiently only for the immediate PAM show-prompt handshake.
        QByteArray utf8 = m_passwordEdit->text().toUtf8();
        m_passwordEdit->clear();
        m_pendingPassword.assign(utf8.constData(), static_cast<std::size_t>(utf8.size()));
        utf8.fill('\0');
        m_wipeTimer.start();
        syncUiToState();

        std::string err;
        if (!m_bridge.authenticate(m_sm.selectedUsername(), err)) {
            secureWipe(m_pendingPassword);
            m_wipeTimer.stop();
            (void)m_sm.authenticationFailed(err);
            syncUiToState();
        }
    }

    void handlePrompt(const std::string& text, bool isSecret) {
        if (isSecret) {
            std::string err;
            const bool sent = m_bridge.respond(m_pendingPassword.c_str(), err);
            secureWipe(m_pendingPassword);
            m_wipeTimer.stop();
            if (!sent) {
                (void)m_sm.authenticationFailed(err);
                syncUiToState();
            }
            return;
        }
        m_pwStatus->setText(QString::fromStdString(text));
    }

    void handleMessage(const std::string& text, bool) {
        if (!text.empty()) {
            m_pwStatus->setText(QString::fromStdString(text));
        }
    }

    void handleAuthComplete(bool authenticated) {
        secureWipe(m_pendingPassword);
        m_wipeTimer.stop();
        if (!authenticated) {
            m_bridge.cancelAuthentication();
            (void)m_sm.authenticationFailed("Password is incorrect. Please try again.");
            syncUiToState();
            return;
        }
        (void)m_sm.authenticationSucceeded();
        stopManagedA11yProcesses();
        syncUiToState();

        const std::string sessKey = !m_defaultSessionKey.empty() ? m_defaultSessionKey : std::string("giri-space-modern");
        std::string err;
        if (!m_bridge.startSession(sessKey, err)) {
            (void)m_sm.backToAccountList();
            showError(QString::fromStdString(err));
            return;
        }
        (void)m_sm.completeSessionStartOrSwitch();
    }
};

} // namespace

int main(int argc, char* argv[]) {
    bool verify = false;
    std::string previewAccountsOut;
    std::string previewPasswordOut;
    std::string previewLightOut;
    std::string previewA11yOut;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--verify") {
            verify = true;
        } else if (arg == "--preview-accounts" && i + 1 < argc) {
            previewAccountsOut = argv[++i];
        } else if (arg == "--preview-lock" && i + 1 < argc) {
            previewPasswordOut = argv[++i];
        } else if (arg == "--preview-light" && i + 1 < argc) {
            previewLightOut = argv[++i];
        } else if (arg == "--preview-a11y" && i + 1 < argc) {
            previewA11yOut = argv[++i];
        }
    }

    const bool headless = verify || !previewAccountsOut.empty() || !previewPasswordOut.empty() ||
                          !previewLightOut.empty() || !previewA11yOut.empty();
    if (headless && std::getenv("QT_QPA_PLATFORM") == nullptr) {
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    }

    QApplication app(argc, argv);

    if (verify) {
        GiriGreeterWindow win(/*verifyMode=*/true);
        win.setPreviewAccounts({
            {"alice", "Alice Verma", "", 1001, true, true, false, "2", false},
            {"bob", "Bob Singh", "", 1002, false, false, false, "", false}
        });
        if (win.stateMachine().state() != MultiUserState::GreeterAccountSelect ||
            win.stateMachine().requiresUsernameInput() ||
            !win.stateMachine().showSwitchUserAction() ||
            win.topbarItemCount() != 2 ||
            win.isA11yPanelVisible() ||
            win.isOskRunning()) {
            std::cerr << "GIRI_GREETER_NATIVE_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_GREETER_NATIVE_OK backend="
                  << (girishell::MultiUserStateMachine::stateName(win.stateMachine().state()))
                  << " topbar=" << win.topbarItemCount()
                  << " a11y_panel=closed_by_default osk_auto=false\n";
        return 0;
    }

    if (!previewAccountsOut.empty() || !previewPasswordOut.empty() ||
        !previewLightOut.empty() || !previewA11yOut.empty()) {
        const std::vector<MultiUserAccount> sample = {
            {"alice", "Alice Verma", "", 1001, true, true, false, "2", false},
            {"bob", "Bob Singh", "", 1002, false, false, false, "", false},
            {"arivera", "Alex Rivera", "", 1003, false, false, false, "", false},
            {"alex", "Alex Rivera", "", 1004, false, false, false, "", false}
        };
        auto save = [&](GiriGreeterWindow& w, const std::string& p) -> bool {
            w.resize(1280, 800);
            QImage img(1280, 800, QImage::Format_ARGB32_Premultiplied);
            w.render(&img);
            return img.save(QString::fromStdString(p));
        };
        if (!previewAccountsOut.empty()) {
            GiriGreeterWindow w(/*verifyMode=*/true);
            w.setPreviewAccounts(sample);
            if (!save(w, previewAccountsOut)) return 1;
            std::cout << "GREETER_PREVIEW_OK " << previewAccountsOut << "\n";
        }
        if (!previewPasswordOut.empty()) {
            GiriGreeterWindow w(/*verifyMode=*/true, /*previewLock=*/true);
            w.setPreviewAccounts(sample);
            if (!save(w, previewPasswordOut)) return 1;
            std::cout << "GREETER_PREVIEW_OK " << previewPasswordOut << "\n";
        }
        if (!previewLightOut.empty()) {
            GiriGreeterWindow w(/*verifyMode=*/true);
            w.setLightTheme(true);
            w.setPreviewAccounts(sample);
            if (!save(w, previewLightOut)) return 1;
            std::cout << "GREETER_PREVIEW_OK " << previewLightOut << "\n";
        }
        if (!previewA11yOut.empty()) {
            GiriGreeterWindow w(/*verifyMode=*/true, /*previewLock=*/true);
            w.resize(1280, 800);
            w.setPreviewAccounts(sample);
            w.setA11yPanelOpen(true);
            if (!save(w, previewA11yOut)) return 1;
            std::cout << "GREETER_PREVIEW_OK " << previewA11yOut << "\n";
        }
        return 0;
    }

    GiriGreeterWindow win;
    win.showFullScreen();
    win.raise();
    win.activateWindow();
    return app.exec();
}
