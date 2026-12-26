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

#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QStackedWidget>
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
        volatile char* p = s.data();
        for (std::size_t i = 0; i < s.size(); ++i) {
            p[i] = '\0';
        }
        s.clear();
    }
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

QImage loadBlurredWallpaper(int w, int h, bool reducedEffects) {
    const char* cands[] = {
        "/usr/share/backgrounds/giri-os/wallpaper_001.png",
        "branding/wallpapers/wallpaper_001.png"
    };
    for (const char* path : cands) {
        if (QFileInfo::exists(QString::fromUtf8(path))) {
            QImage wp(QString::fromUtf8(path));
            if (!wp.isNull()) {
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
        }
    }
    return {};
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
            if (!m_bridge.connect(std::move(cbs), err)) {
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
        secureWipe(m_pendingPassword);
    }

    MultiUserStateMachine& stateMachine() noexcept { return m_sm; }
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
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (m_bgCache.isNull() && width() > 0 && height() > 0) {
            m_bgCache = loadBlurredWallpaper(width(), height(), m_reducedEffects);
        }
        if (!m_bgCache.isNull()) {
            p.drawImage(0, 0, m_bgCache);
        } else {
            p.fillRect(rect(), m_darkTheme ? QColor(5, 8, 17) : QColor(226, 236, 248));
        }
        p.fillRect(rect(), m_darkTheme ? QColor(5, 8, 17, 148) : QColor(240, 246, 255, 168));
    }

    void keyPressEvent(QKeyEvent* ev) override {
        if (ev->key() == Qt::Key_Escape) {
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
    bool m_reducedEffects{false};
    LightDmBridge m_bridge;
    std::string m_bridgeError;
    MultiUserStateMachine m_sm;
    std::string m_pendingPassword;
    QImage m_bgCache;
    QTimer m_clockTimer;
    QTimer m_wipeTimer;

    QLabel* m_hostLabel{nullptr};
    QLabel* m_clockLabel{nullptr};
    QComboBox* m_sessionBox{nullptr};
    QPushButton* m_themeBtn{nullptr};
    QPushButton* m_restartBtn{nullptr};
    QPushButton* m_shutdownBtn{nullptr};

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

        // Minimal top strip
        auto* top = new QHBoxLayout();
        m_hostLabel = new QLabel(QString::fromStdString(m_bridge.hostname()), this);
        m_hostLabel->setObjectName(QStringLiteral("TopText"));
        auto* brandLbl = new QLabel(QStringLiteral("Giri OS"), this);
        brandLbl->setObjectName(QStringLiteral("Brand"));
        m_clockLabel = new QLabel(this);
        m_clockLabel->setObjectName(QStringLiteral("TopText"));

        m_sessionBox = new QComboBox(this);
        m_sessionBox->setAccessibleName(QStringLiteral("Desktop session"));
        const std::string defSess = m_bridge.defaultSessionKey();
        int defIdx = 0;
        const auto opts = m_bridge.sessions();
        for (std::size_t i = 0; i < opts.size(); ++i) {
            m_sessionBox->addItem(QString::fromStdString(opts[i].name), QString::fromStdString(opts[i].key));
            if (opts[i].key == defSess) {
                defIdx = static_cast<int>(i);
            }
        }
        m_sessionBox->setCurrentIndex(defIdx);

        m_themeBtn = new QPushButton(QStringLiteral("Light"), this);
        m_themeBtn->setObjectName(QStringLiteral("TopBtn"));
        m_themeBtn->setAccessibleName(QStringLiteral("Toggle Light or Dark theme"));
        QObject::connect(m_themeBtn, &QPushButton::clicked, this, [this]() {
            m_darkTheme = !m_darkTheme;
            m_themeBtn->setText(m_darkTheme ? QStringLiteral("Light") : QStringLiteral("Dark"));
            applyTheme();
            rebuildCards();
            syncUiToState();
        });

        m_restartBtn = new QPushButton(QStringLiteral("Restart"), this);
        m_restartBtn->setObjectName(QStringLiteral("TopBtn"));
        m_restartBtn->setEnabled(m_bridge.canRestart());
        QObject::connect(m_restartBtn, &QPushButton::clicked, this, [this]() {
            std::string err;
            if (!m_bridge.restart(err)) {
                showError(QString::fromStdString(err));
            }
        });

        m_shutdownBtn = new QPushButton(QStringLiteral("Shut Down"), this);
        m_shutdownBtn->setObjectName(QStringLiteral("TopBtn"));
        m_shutdownBtn->setEnabled(m_bridge.canShutdown());
        QObject::connect(m_shutdownBtn, &QPushButton::clicked, this, [this]() {
            std::string err;
            if (!m_bridge.shutdown(err)) {
                showError(QString::fromStdString(err));
            }
        });

        top->addWidget(brandLbl);
        top->addSpacing(12);
        top->addWidget(m_hostLabel);
        top->addStretch(1);
        top->addWidget(m_clockLabel);
        top->addStretch(1);
        top->addWidget(m_sessionBox);
        top->addWidget(m_themeBtn);
        top->addWidget(m_restartBtn);
        top->addWidget(m_shutdownBtn);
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

        // Official tagline footer pill
        auto* foot = new QLabel(QStringLiteral("Giri OS  •  A new way to experience computing."), this);
        foot->setAlignment(Qt::AlignCenter);
        foot->setObjectName(QStringLiteral("FooterPill"));
        root->addWidget(foot, 0, Qt::AlignCenter);
    }

    void applyTheme() {
        if (m_darkTheme) {
            setStyleSheet(QStringLiteral(
                "QLabel { color: #F1F5F9; background: transparent; }"
                "QLabel#Brand { font-size: 14px; font-weight: 800; color: #38BDF8; }"
                "QLabel#TopText { font-size: 12px; font-weight: 600; color: #E2E8F0; }"
                "QLabel#HeroTime { font-size: 64px; font-weight: 700; color: #F8FAFC; }"
                "QLabel#HeroDate { font-size: 17px; color: #CBD5E1; }"
                "QLabel#SectionTitle { font-size: 18px; font-weight: 600; color: #E2E8F0; }"
                "QLabel#SelectedName { font-size: 20px; font-weight: 700; color: #F8FAFC; }"
                "QLabel#MutedText { font-size: 12px; color: #94A3B8; }"
                "QLabel#ErrorText { font-size: 12px; font-weight: 600; color: #FCA5A5; }"
                "QLabel#FooterPill { background: rgba(5,8,17,165); color: #CBD5E1; border-radius: 12px; padding: 5px 16px; font-size: 11px; }"
                "QWidget#GlassCard { background: rgba(10,17,34,218); border: 1px solid rgba(56,189,248,110); border-radius: 20px; }"
                "QPushButton { background: rgba(15,25,48,210); color: #F1F5F9; border: 1px solid rgba(148,163,184,70); border-radius: 14px; padding: 6px 14px; font-weight: 600; outline: none; }"
                "QPushButton:hover, QPushButton:focus { background: rgba(24,45,86,235); border: 2px solid #38BDF8; outline: none; }"
                "QPushButton#TopBtn { border-radius: 10px; font-size: 12px; padding: 5px 12px; }"
                "QPushButton#PrimaryBtn { background: #2563EB; border: 1px solid #38BDF8; color: #FFFFFF; border-radius: 12px; font-weight: 700; outline: none; }"
                "QPushButton#PrimaryBtn:hover, QPushButton#PrimaryBtn:focus { background: #1D4ED8; border: 2px solid #7DD3FC; }"
                "QPushButton#PrimaryBtn:disabled { background: #1E293B; color: #64748B; border-color: #334155; }"
                "QPushButton#SecondaryBtn { background: transparent; border: 1px solid rgba(148,163,184,85); color: #E2E8F0; border-radius: 12px; outline: none; }"
                "QPushButton#SecondaryBtn:hover, QPushButton#SecondaryBtn:focus { background: rgba(24,45,86,180); border: 2px solid #38BDF8; }"
                "QLineEdit { background: rgba(13,22,41,235); color: #F8FAFC; border: 1px solid rgba(56,189,248,120); border-radius: 12px; padding: 0 14px; font-size: 14px; }"
                "QLineEdit:focus { border: 2px solid #38BDF8; }"
                "QComboBox { background: rgba(15,25,48,215); color: #F1F5F9; border: 1px solid rgba(148,163,184,80); border-radius: 10px; padding: 4px 10px; }"
                "QComboBox:focus { border: 2px solid #38BDF8; }"
                "QComboBox QAbstractItemView { background: #0F1A30; color: #F1F5F9; selection-background-color: #2563EB; selection-color: #FFFFFF; }"
            ));
        } else {
            setStyleSheet(QStringLiteral(
                "QLabel { color: #0F172A; background: transparent; }"
                "QLabel#Brand { font-size: 14px; font-weight: 800; color: #1D4ED8; }"
                "QLabel#TopText { font-size: 12px; font-weight: 600; color: #0F172A; }"
                "QLabel#HeroTime { font-size: 64px; font-weight: 700; color: #0F172A; }"
                "QLabel#HeroDate { font-size: 17px; color: #334155; }"
                "QLabel#SectionTitle { font-size: 18px; font-weight: 600; color: #0F172A; }"
                "QLabel#SelectedName { font-size: 20px; font-weight: 700; color: #0F172A; }"
                "QLabel#MutedText { font-size: 12px; color: #475569; }"
                "QLabel#ErrorText { font-size: 12px; font-weight: 600; color: #B91C1C; }"
                "QLabel#FooterPill { background: rgba(255,255,255,205); color: #334155; border-radius: 12px; padding: 5px 16px; font-size: 11px; }"
                "QWidget#GlassCard { background: rgba(255,255,255,228); border: 1px solid rgba(37,99,235,110); border-radius: 20px; }"
                "QPushButton { background: rgba(255,255,255,215); color: #0F172A; border: 1px solid rgba(15,23,42,40); border-radius: 14px; padding: 6px 14px; font-weight: 600; outline: none; }"
                "QPushButton:hover, QPushButton:focus { background: #E0F2FE; border: 2px solid #2563EB; outline: none; }"
                "QPushButton#TopBtn { border-radius: 10px; font-size: 12px; padding: 5px 12px; }"
                "QPushButton#PrimaryBtn { background: #2563EB; border: 1px solid #1D4ED8; color: #FFFFFF; border-radius: 12px; font-weight: 700; outline: none; }"
                "QPushButton#PrimaryBtn:hover, QPushButton#PrimaryBtn:focus { background: #1D4ED8; border: 2px solid #0F172A; }"
                "QPushButton#PrimaryBtn:disabled { background: #CBD5E1; color: #64748B; border-color: #94A3B8; }"
                "QPushButton#SecondaryBtn { background: transparent; border: 1px solid rgba(15,23,42,60); color: #0F172A; border-radius: 12px; outline: none; }"
                "QPushButton#SecondaryBtn:hover, QPushButton#SecondaryBtn:focus { background: #E0F2FE; border: 2px solid #2563EB; }"
                "QLineEdit { background: #FFFFFF; color: #0F172A; border: 1px solid #94A3B8; border-radius: 12px; padding: 0 14px; font-size: 14px; }"
                "QLineEdit:focus { border: 2px solid #2563EB; }"
                "QComboBox { background: #FFFFFF; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 10px; padding: 4px 10px; }"
                "QComboBox:focus { border: 2px solid #2563EB; }"
                "QComboBox QAbstractItemView { background: #FFFFFF; color: #0F172A; selection-background-color: #2563EB; selection-color: #FFFFFF; }"
            ));
        }
        update();
    }

    void updateClock() {
        const QDateTime now = QDateTime::currentDateTime();
        m_clockLabel->setText(now.toString(QStringLiteral("ddd MMM d • HH:mm")));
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
        syncUiToState();

        const QVariant sessVar = m_sessionBox->currentData();
        const std::string sessKey = sessVar.isValid() ? sessVar.toString().toStdString() : std::string("giri-space-classic");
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
        }
    }

    const bool headless = verify || !previewAccountsOut.empty() || !previewPasswordOut.empty() || !previewLightOut.empty();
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
            !win.stateMachine().showSwitchUserAction()) {
            std::cerr << "GIRI_GREETER_NATIVE_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_GREETER_NATIVE_OK backend="
                  << (girishell::MultiUserStateMachine::stateName(win.stateMachine().state()))
                  << "\n";
        return 0;
    }

    if (!previewAccountsOut.empty() || !previewPasswordOut.empty() || !previewLightOut.empty()) {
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
        return 0;
    }

    GiriGreeterWindow win;
    win.showFullScreen();
    win.raise();
    win.activateWindow();
    return app.exec();
}
