/*
 * Giri OS — Native C++20 / Qt6 Sliding Multi-User Account Switcher
 *
 * Security-separated presentation layer powered by GiriOS::giriaccounts
 * and GiriOS::shell_core (LockLayout easing + PersonalizationConfig).
 * - Circle-free rounded-square identity badges (zero decorative circles).
 * - Lock-first switching: invokes `giri-lock` before `loginctl activate`
 *   or `dm-tool switch-to-user`. Never checks passwords in UI code.
 */

#include <QApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QStandardPaths>
#include <QStringList>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/LockLayout.hpp"
#include "girishell/MultiUserStateMachine.hpp"
#include "girishell/PersonalizationConfig.hpp"

extern "C" {
#include "giriaccounts/giriaccounts.h"
}

namespace {

class AccountSwitcherWindow final : public QWidget {
public:
    explicit AccountSwitcherWindow(bool verifyMode = false)
        : QWidget(nullptr), m_verifyMode(verifyMode) {
        giri::shell::DockModel unusedDock;
        giri::shell::ConfigStore store;
        store.load(m_cfg, unusedDock);

        const bool light = (m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light);
        const QString bgHex = light ? QStringLiteral("#EEF3FB") : QStringLiteral("#050811");
        const QString fgHex = light ? QStringLiteral("#0F172A") : QStringLiteral("#f1f5f9");
        const QString subHex = light ? QStringLiteral("#475569") : QStringLiteral("#94a3b8");
        const QString panelBg = light ? QStringLiteral("#FFFFFF") : QStringLiteral("#0a1122");
        const QString panelBd = light ? QStringLiteral("#CBD5E1") : QStringLiteral("#22365c");
        const QString btnBg = light ? QStringLiteral("#E2E8F0") : QStringLiteral("#101a30");
        const QString priBg = light ? QStringLiteral("#DBEAFE") : QStringLiteral("#1a3363");
        setWindowTitle(QStringLiteral("Giri Horizon — Account Switcher"));
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        setStyleSheet(QStringLiteral("background: %1; color: %2;").arg(bgHex, fgHex));

        if (const QScreen* scr = QGuiApplication::primaryScreen()) {
            setGeometry(scr->geometry());
        } else {
            resize(1280, 720);
        }

        (void)giri_accounts_discover(nullptr, &m_accounts);
        std::vector<girishell::MultiUserAccount> muAccounts;
        if (m_accounts.available) {
            muAccounts.reserve(m_accounts.count);
            for (std::size_t i = 0; i < m_accounts.count; ++i) {
                const auto& ent = m_accounts.entries[i];
                girishell::MultiUserAccount mu;
                mu.username = ent.username;
                mu.displayName = ent.display_name;
                mu.avatarPath = ent.avatar_path;
                mu.uid = ent.uid;
                mu.hasActiveSession = (ent.session_count > 0U);
                mu.sessionLocked = (ent.locked_known && ent.locked);
                mu.accountDisabled = false;
                muAccounts.push_back(std::move(mu));
            }
        }
        m_stateMachine.setAccounts(std::move(muAccounts));

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(40, 28, 40, 32);

        auto* brand = new QLabel(QStringLiteral("Giri OS"), this);
        brand->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700;"));
        root->addWidget(brand, 0, Qt::AlignLeft);
        root->addStretch(1);

        // Cover view
        m_coverPanel = new QWidget(this);
        auto* coverLay = new QVBoxLayout(m_coverPanel);
        m_clockLabel = new QLabel(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm")), m_coverPanel);
        m_clockLabel->setStyleSheet(QStringLiteral("font-size: 68px; font-weight: 700;"));
        m_clockLabel->setAlignment(Qt::AlignCenter);
        coverLay->addWidget(m_clockLabel);

        m_dateLabel = new QLabel(QDateTime::currentDateTime().toString(QStringLiteral("dddd, MMMM d")), m_coverPanel);
        m_dateLabel->setStyleSheet(QStringLiteral("font-size: 18px; color: %1;").arg(subHex));
        m_dateLabel->setAlignment(Qt::AlignCenter);
        coverLay->addWidget(m_dateLabel);

        auto* btnEnter = new QPushButton(QStringLiteral("Unlock or Switch Account"), m_coverPanel);
        btnEnter->setStyleSheet(QStringLiteral(
            "QPushButton { background: %2; border: 1px solid %1; border-radius: 14px; padding: 10px 24px; font-weight: 700; color: %3; }"
            "QPushButton:hover { border-width: 2px; }"
        ).arg(QString::fromStdString(m_cfg.appearance().accentHex), priBg, fgHex));
        connect(btnEnter, &QPushButton::clicked, this, [this]() { showAccounts(); });
        coverLay->addWidget(btnEnter, 0, Qt::AlignCenter);
        root->addWidget(m_coverPanel);

        // Accounts view
        m_accountsPanel = new QWidget(this);
        m_accountsPanel->setStyleSheet(QStringLiteral("background: %1; border: 1px solid %2; border-radius: 20px;").arg(panelBg, panelBd));
        auto* acctLay = new QVBoxLayout(m_accountsPanel);
        acctLay->setContentsMargins(28, 24, 28, 24);

        auto* hdr = new QLabel(QStringLiteral("Select Account"), m_accountsPanel);
        hdr->setStyleSheet(QStringLiteral("border: none; font-size: 20px; font-weight: 700;"));
        acctLay->addWidget(hdr);

        auto* sub = new QLabel(QStringLiteral("Switching locks your current session first. Authentication is enforced by PAM / LightDM."), m_accountsPanel);
        sub->setStyleSheet(QStringLiteral("border: none; color: %1; font-size: 12px;").arg(subHex));
        acctLay->addWidget(sub);

        m_cardsRow = new QHBoxLayout();
        acctLay->addLayout(m_cardsRow);

        m_statusLabel = new QLabel(m_accountsPanel);
        m_statusLabel->setStyleSheet(QStringLiteral("border: none; color: %1;").arg(subHex));
        acctLay->addWidget(m_statusLabel);

        auto* btnRow = new QHBoxLayout();
        auto* btnBack = new QPushButton(QStringLiteral("Back"), m_accountsPanel);
        btnBack->setStyleSheet(QStringLiteral("background: %1; border: 1px solid %2; border-radius: 10px; padding: 8px 18px; color: %3;").arg(btnBg, panelBd, fgHex));
        connect(btnBack, &QPushButton::clicked, this, [this]() { showCover(); });
        btnRow->addWidget(btnBack);
        btnRow->addStretch(1);

        m_primaryBtn = new QPushButton(QStringLiteral("Lock && Authenticate (PAM)"), m_accountsPanel);
        m_primaryBtn->setStyleSheet(QStringLiteral(
            "background: %2; border: 1px solid %1; border-radius: 10px; padding: 8px 20px; font-weight: 700; color: %3;"
        ).arg(QString::fromStdString(m_cfg.appearance().accentHex), priBg, fgHex));
        connect(m_primaryBtn, &QPushButton::clicked, this, [this]() { activateSelected(); });
        btnRow->addWidget(m_primaryBtn);
        acctLay->addLayout(btnRow);

        m_accountsPanel->hide();
        root->addWidget(m_accountsPanel);
        root->addStretch(1);

        renderCards();
        if (!m_verifyMode) {
            connect(&m_clockTimer, &QTimer::timeout, this, [this]() {
                m_clockLabel->setText(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm")));
                m_dateLabel->setText(QDateTime::currentDateTime().toString(QStringLiteral("dddd, MMMM d")));
            });
            m_clockTimer.start(1000);
        }
    }

    void showAccounts() {
        m_showingAccounts = true;
        m_coverPanel->hide();
        m_accountsPanel->show();
    }

    void showCover() {
        m_showingAccounts = false;
        m_accountsPanel->hide();
        m_coverPanel->show();
    }

    bool showingAccounts() const noexcept { return m_showingAccounts; }

protected:
    void keyPressEvent(QKeyEvent* ev) override {
        if (ev->key() == Qt::Key_Escape) {
            close();
            return;
        }
        if (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter) {
            if (m_showingAccounts) {
                activateSelected();
            } else {
                showAccounts();
            }
            return;
        }
        if (m_showingAccounts && !m_stateMachine.accounts().empty()) {
            const std::size_t n = m_stateMachine.accounts().size();
            if (ev->key() == Qt::Key_Left && m_selectedIdx > 0U) {
                --m_selectedIdx;
                renderCards();
            } else if (ev->key() == Qt::Key_Right && m_selectedIdx + 1U < n) {
                ++m_selectedIdx;
                renderCards();
            }
        }
    }

private:
    void renderCards() {
        while (QLayoutItem* item = m_cardsRow->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        const auto& muList = m_stateMachine.accounts();
        if (!m_accounts.available || muList.empty()) {
            auto* empty = new QLabel(QStringLiteral("No eligible local Linux accounts discovered."), m_accountsPanel);
            empty->setStyleSheet(QStringLiteral("border: none; color: #94a3b8; padding: 24px;"));
            m_cardsRow->addWidget(empty);
            m_primaryBtn->setText(QStringLiteral("Close"));
            return;
        }
        if (m_selectedIdx >= muList.size()) {
            m_selectedIdx = 0U;
        }
        for (std::size_t i = 0; i < muList.size(); ++i) {
            const auto& mu = muList[i];
            bool isCurrent = false;
            for (std::size_t j = 0; j < m_accounts.count; ++j) {
                if (mu.username == m_accounts.entries[j].username) {
                    isCurrent = m_accounts.entries[j].is_current;
                    break;
                }
            }
            const bool sel = (i == m_selectedIdx);
            auto* card = new QPushButton(m_accountsPanel);
            const QString role = isCurrent ? QStringLiteral("Current session") :
                                 mu.sessionLocked ? QStringLiteral("Locked") :
                                 mu.hasActiveSession ? QStringLiteral("Signed in") :
                                 QStringLiteral("Sign in");
            const QString shownName = QString::fromStdString(
                girishell::MultiUserStateMachine::truncateDisplayName(mu.displayName));
            const QString badge = QString::fromStdString(
                girishell::MultiUserStateMachine::formatInitial(mu.displayName, mu.username));
            const QString userSub = mu.disambiguateUsername
                ? QStringLiteral("\n@") + QString::fromStdString(mu.username)
                : QStringLiteral("");
            bool paintedAvatar = false;
            if (!mu.avatarPath.empty()) {
                const QString ap = QString::fromStdString(mu.avatarPath);
                const QFileInfo fi(ap);
                if (fi.exists() && fi.isFile() && !fi.isSymLink() && fi.isReadable() && fi.size() <= 4 * 1024 * 1024) {
                    QImage rawImg(ap);
                    if (!rawImg.isNull()) {
                        const int sz = 44;
                        QImage scaled = rawImg.scaled(sz, sz, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
                        const int sx = std::max(0, (scaled.width() - sz) / 2);
                        const int sy = std::max(0, (scaled.height() - sz) / 2);
                        QImage cropped = scaled.copy(sx, sy, sz, sz);
                        QPixmap rounded(sz, sz);
                        rounded.fill(Qt::transparent);
                        QPainter apPainter(&rounded);
                        apPainter.setRenderHint(QPainter::Antialiasing, true);
                        QPainterPath apPath;
                        apPath.addRoundedRect(QRectF(0, 0, sz, sz), 10.0, 10.0);
                        apPainter.setClipPath(apPath);
                        apPainter.drawImage(0, 0, cropped);
                        card->setIcon(QIcon(rounded));
                        card->setIconSize(QSize(sz, sz));
                        card->setText(QStringLiteral("%1%2\n%3").arg(shownName, userSub, role));
                        paintedAvatar = true;
                    }
                }
            }
            if (!paintedAvatar) {
                card->setText(QStringLiteral("[%1]  %2%3\n%4").arg(badge, shownName, userSub, role));
            }
            card->setAccessibleName(QStringLiteral("%1, %2").arg(shownName, role));
            card->setMinimumSize(172, 128);
            // Rounded-square card styling — zero circular badges
            const bool light = (m_cfg.appearance().themeMode == giri::shell::ThemeMode::Light);
            const QString selBg = light ? QStringLiteral("#DBEAFE") : QStringLiteral("#19305c");
            const QString idleBg = light ? QStringLiteral("#F1F5F9") : QStringLiteral("#101a30");
            const QString idleBd = light ? QStringLiteral("#CBD5E1") : QStringLiteral("#1e2f52");
            card->setStyleSheet(QStringLiteral(
                "QPushButton { background: %1; border: 1px solid %2; border-radius: 14px; padding: 12px; font-weight: 600; text-align: left; }"
            ).arg(sel ? selBg : idleBg,
                  sel ? QString::fromStdString(m_cfg.appearance().accentHex) : idleBd));
            connect(card, &QPushButton::clicked, this, [this, i]() {
                m_selectedIdx = i;
                renderCards();
            });
            m_cardsRow->addWidget(card);
        }
        const auto& cur = muList[m_selectedIdx];
        bool curIsCurrent = false;
        for (std::size_t j = 0; j < m_accounts.count; ++j) {
            if (cur.username == m_accounts.entries[j].username) {
                curIsCurrent = m_accounts.entries[j].is_current;
                break;
            }
        }
        m_primaryBtn->setText(curIsCurrent
            ? QStringLiteral("Lock && Authenticate (PAM)")
            : QStringLiteral("Switch to %1").arg(QString::fromStdString(
                girishell::MultiUserStateMachine::truncateDisplayName(cur.displayName))));
    }

    void activateSelected() {
        const auto& muList = m_stateMachine.accounts();
        if (!m_accounts.available || muList.empty()) {
            close();
            return;
        }
        if (m_selectedIdx >= muList.size()) {
            m_selectedIdx = 0U;
        }
        const auto& selectedMu = muList[m_selectedIdx];
        giri_switch_plan_t plan{};
        if (giri_accounts_build_switch_plan(&m_accounts, nullptr, 0U, selectedMu.username.c_str(), &plan) != GIRI_ACCOUNTS_OK) {
            m_statusLabel->setText(QString::fromUtf8(plan.reason));
            return;
        }
        // Fail-closed lock-first boundary: never switch away without securing the current session.
        const QString lockBin = QFile::exists(QStringLiteral("/usr/bin/giri-lock"))
            ? QStringLiteral("/usr/bin/giri-lock")
            : QStandardPaths::findExecutable(QStringLiteral("giri-lock"));
        if (lockBin.isEmpty()) {
            m_statusLabel->setText(QStringLiteral("Session switch blocked: giri-lock is unavailable."));
            return;
        }
        const QString loginctl = QFile::exists(QStringLiteral("/usr/bin/loginctl"))
            ? QStringLiteral("/usr/bin/loginctl")
            : QStandardPaths::findExecutable(QStringLiteral("loginctl"));
        if (loginctl.isEmpty()) {
            m_statusLabel->setText(QStringLiteral("Session switch blocked: loginctl is unavailable."));
            return;
        }
        const int lockSessionRc = QProcess::execute(loginctl, {QStringLiteral("lock-session")});
        if (lockSessionRc != 0) {
            m_statusLabel->setText(QStringLiteral("Session switch blocked: loginctl lock-session failed (rc=%1).").arg(lockSessionRc));
            return;
        }
        const QStringList lockArgs = (plan.action == GIRI_SWITCH_DM_TOOL_USER)
            ? QStringList{QStringLiteral("--switch-user")}
            : QStringList{};
        qint64 lockPid = 0;
        const bool lockStarted = QProcess::startDetached(lockBin, lockArgs, QString(), &lockPid);
        if (!lockStarted || lockPid <= 0) {
            m_statusLabel->setText(QStringLiteral("Session switch blocked: failed to start giri-lock."));
            return;
        }
        // Brief handoff delay so X11 grab / light-locker initiates before VT switch.
        QThread::msleep(350);
        if (plan.action == GIRI_SWITCH_ACTIVATE_SESSION && plan.target_session_id[0] != '\0') {
            QProcess::startDetached(loginctl, {QStringLiteral("activate"), QString::fromUtf8(plan.target_session_id)});
            close();
            return;
        }
        if (plan.action == GIRI_SWITCH_DM_TOOL_USER) {
            const QString dmTool = QFile::exists(QStringLiteral("/usr/bin/dm-tool"))
                ? QStringLiteral("/usr/bin/dm-tool")
                : QStandardPaths::findExecutable(QStringLiteral("dm-tool"));
            if (!dmTool.isEmpty()) {
                QProcess::startDetached(dmTool, {QStringLiteral("switch-to-user"), QString::fromUtf8(plan.target_username)});
            } else {
                m_statusLabel->setText(QStringLiteral("dm-tool not installed; current session lock engaged."));
                return;
            }
        }
        close();
    }

    bool m_verifyMode{false};
    bool m_showingAccounts{false};
    std::size_t m_selectedIdx{0};
    giri::shell::PersonalizationConfig m_cfg;
    giri_accounts_list_t m_accounts{};
    girishell::MultiUserStateMachine m_stateMachine;
    QWidget* m_coverPanel{nullptr};
    QWidget* m_accountsPanel{nullptr};
    QHBoxLayout* m_cardsRow{nullptr};
    QLabel* m_clockLabel{nullptr};
    QLabel* m_dateLabel{nullptr};
    QLabel* m_statusLabel{nullptr};
    QPushButton* m_primaryBtn{nullptr};
    QTimer m_clockTimer;
};

}  // namespace

int main(int argc, char* argv[]) {
    bool verify = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--verify") {
            verify = true;
            if (std::getenv("QT_QPA_PLATFORM") == nullptr) {
                qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
            }
        }
    }
    QApplication app(argc, argv);
    AccountSwitcherWindow win(verify);
    if (verify) {
        win.showAccounts();
        if (!win.showingAccounts()) {
            return 1;
        }
        win.showCover();
        if (win.showingAccounts()) {
            return 1;
        }
        std::cout << "GIRI_ACCOUNT_SWITCHER_NATIVE_OK\n";
        return 0;
    }
    win.showFullScreen();
    return app.exec();
}
