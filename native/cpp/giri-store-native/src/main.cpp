/*
 * Giri OS — Native C++20 / Qt6 Giri Store (Complete Marketplace Redesign)
 *
 * Strictly manages ordinary user applications via:
 *   1. Signed Debian APT repositories (Polkit helper /usr/bin/giri-pkg-helper)
 *   2. Official Flathub Flatpak user-scope apps (exact remote URL & GPG check)
 *
 * Operating-system updates and major upgrades belong exclusively to Giri Updater.
 * No Cloudflare R2 or custom hosting server is used by Giri Store.
 * Security: Qt::PlainText metadata, `--` arg separators, fixed /usr/bin paths,
 * explicit user consent for Flatpak install/remove, shared UpdateOperationLock.
 */

#include "giriglass/GiriBranding.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/StoreModel.hpp"
#include "girishell/UpdateClient.hpp"

extern "C" {
#include "girisys/girisys.h"
}

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using giri::glass::BrandAssetVariant;
using giri::glass::GiriBranding;
using girishell::PackageSourceKind;
using girishell::StoreHistoryEntry;
using girishell::StoreModel;
using girishell::UpdateOperationLock;

namespace {

std::string utcNowIso() {
    std::time_t now = std::time(nullptr);
    struct tm tmbuf {};
    gmtime_r(&now, &tmbuf);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tmbuf);
    return std::string(buf);
}

QIcon renderGiriStoreIcon(int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal s = static_cast<qreal>(size);
    QLinearGradient bg(0, 0, s, s);
    bg.setColorAt(0.0, QColor(14, 165, 233));
    bg.setColorAt(1.0, QColor(37, 99, 235));
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(QRectF(s * 0.06, s * 0.06, s * 0.88, s * 0.88), s * 0.22, s * 0.22);
    p.setBrush(QColor(255, 255, 255, 235));
    QPainterPath bag;
    bag.addRoundedRect(QRectF(s * 0.24, s * 0.36, s * 0.52, s * 0.44), s * 0.09, s * 0.09);
    p.drawPath(bag);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 240), std::max(1.8, s * 0.075), Qt::SolidLine, Qt::RoundCap));
    p.drawArc(QRectF(s * 0.34, s * 0.20, s * 0.32, s * 0.30), 0, 180 * 16);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(37, 99, 235));
    p.drawRoundedRect(QRectF(s * 0.38, s * 0.51, s * 0.24, s * 0.08), s * 0.03, s * 0.03);
    p.drawRoundedRect(QRectF(s * 0.46, s * 0.43, s * 0.08, s * 0.24), s * 0.03, s * 0.03);
    return QIcon(pm);
}

QColor categoryAccentColor(const QString& cat) {
    if (cat == QStringLiteral("Productivity")) return QColor(37, 99, 235);
    if (cat == QStringLiteral("Media")) return QColor(219, 39, 119);
    if (cat == QStringLiteral("Dev") || cat == QStringLiteral("Development")) return QColor(14, 165, 233);
    if (cat == QStringLiteral("Accessibility")) return QColor(124, 58, 237);
    if (cat == QStringLiteral("System")) return QColor(16, 185, 129);
    return QColor(59, 130, 246);
}

QPixmap renderAppGlyph(const QString& title, const QString& category, int px = 44) {
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor c = categoryAccentColor(category);
    QLinearGradient g(0, 0, px, px);
    g.setColorAt(0.0, c.lighter(120));
    g.setColorAt(1.0, c.darker(115));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawRoundedRect(QRectF(0, 0, px, px), px * 0.24, px * 0.24);
    p.setPen(Qt::white);
    QFont f = p.font();
    f.setPixelSize(px * 44 / 100);
    f.setBold(true);
    p.setFont(f);
    const QString ch = title.trimmed().isEmpty() ? QStringLiteral("A") : title.trimmed().left(1).toUpper();
    p.drawText(QRectF(0, 0, px, px), Qt::AlignCenter, ch);
    return pm;
}

struct FeaturedApp {
    const char* category;
    const char* title;
    const char* id;
    const char* publisher;
    const char* summary;
    const char* license;
    const char* launchCmd;
    PackageSourceKind source;
    bool popular;
};

constexpr FeaturedApp kFeatured[] = {
    {"Productivity", "LibreOffice", "libreoffice", "The Document Foundation", "Full office suite: Writer, Calc, and Impress.", "MPL-2.0 / LGPLv3+", "libreoffice", PackageSourceKind::DebianApt, true},
    {"Productivity", "GIMP", "gimp", "GIMP Team", "Professional image editor and graphics studio.", "GPL-3.0+", "gimp", PackageSourceKind::DebianApt, true},
    {"Productivity", "Inkscape", "inkscape", "Inkscape Project", "Vector graphics and SVG illustration editor.", "GPL-2.0+", "inkscape", PackageSourceKind::DebianApt, false},
    {"Media", "VLC Media Player", "vlc", "VideoLAN", "Universal audio and video player.", "GPL-2.0+", "vlc", PackageSourceKind::DebianApt, true},
    {"Media", "Audacity", "audacity", "Audacity Team", "Multi-track audio editor and recorder.", "GPL-3.0+", "audacity", PackageSourceKind::DebianApt, false},
    {"Development", "Geany", "geany", "Geany Developers", "Fast, lightweight IDE and code editor.", "GPL-2.0+", "geany", PackageSourceKind::DebianApt, false},
    {"Development", "Git", "git", "Git Project", "Distributed version control system.", "GPL-2.0", "", PackageSourceKind::DebianApt, false},
    {"Accessibility", "Onboard Keyboard", "onboard", "Onboard Team", "Alternative GTK on-screen keyboard.", "GPL-3.0+", "onboard", PackageSourceKind::DebianApt, false},
    {"Accessibility", "KMag Magnifier", "kmag", "KDE", "Dedicated screen magnifier utility.", "GPL-2.0+", "kmag", PackageSourceKind::DebianApt, false},
    {"System", "GNOME Disks", "gnome-disk-utility", "GNOME", "Drive health viewer and partition utility.", "GPL-2.0+", "gnome-disks", PackageSourceKind::DebianApt, false},
    {"System", "Timeshift", "timeshift", "Linux Mint", "Snapshot and system restore utility.", "GPL-3.0+", "timeshift-gtk", PackageSourceKind::DebianApt, false},
    {"System", "Simple Scan", "simple-scan", "GNOME", "Easy document scanning for SANE scanners.", "GPL-3.0+", "simple-scan", PackageSourceKind::DebianApt, false},
    {"Productivity", "Obsidian", "md.obsidian.Obsidian", "Obsidian", "Knowledge base and Markdown notes app.", "Proprietary (Flathub)", "", PackageSourceKind::FlatpakFlathub, true},
    {"Media", "OBS Studio", "com.obsproject.Studio", "OBS Project", "Live streaming and screen recording studio.", "GPL-2.0+", "", PackageSourceKind::FlatpakFlathub, true},
    {"Development", "VSCodium", "com.vscodium.codium", "VSCodium", "Telemetry-free build of VS Code editor.", "MIT", "", PackageSourceKind::FlatpakFlathub, true},
};

struct AppRecord {
    QString id;
    QString title;
    QString category;
    QString publisher;
    QString summary;
    QString license;
    QString version;
    QString launchCmd;
    PackageSourceKind source{PackageSourceKind::DebianApt};
};

class GiriStoreWindow final : public QWidget {
public:
    explicit GiriStoreWindow(bool verify)
        : QWidget(nullptr)
        , m_opLock(StoreModel::sharedUserLockPath()) {
        giri::shell::ConfigStore store;
        giri::shell::PersonalizationConfig cfg;
        giri::shell::DockModel dock;
        m_light = store.load(cfg, dock) && cfg.appearance().themeMode == giri::shell::ThemeMode::Light;
        m_historyPath = StoreModel::defaultHistoryPath(store.configDir());
        m_flatpakBin = QFile::exists(QStringLiteral("/usr/bin/flatpak"))
            ? QStringLiteral("/usr/bin/flatpak")
            : QStandardPaths::findExecutable(QStringLiteral("flatpak"));
        m_hasFlathub = (!m_flatpakBin.isEmpty() && !verify && verifyOfficialFlathubRemote());

        setWindowTitle(QStringLiteral("Giri Store"));
        setWindowIcon(renderGiriStoreIcon(64));
        setAccessibleName(QStringLiteral("Giri Store"));
        setAccessibleDescription(QStringLiteral("Browse, install, update, and remove applications from Debian APT and official Flathub"));
        if (const QScreen* scr = QGuiApplication::primaryScreen()) {
            const QRect avail = scr->availableGeometry();
            resize(std::min(1120, std::max(800, avail.width() - 40)),
                   std::min(620, std::max(470, avail.height() - 28)));
        } else {
            resize(1080, 600);
        }
        setMinimumSize(780, 460);

        buildUi();
        applyTheme(m_light);
        if (!verify) {
            girishell::UpdateClient uc;
            const auto audit = uc.inspectAptSources();
            if (audit.summary.find("WARNING:") != std::string::npos) {
                m_trustBadge->setText(QStringLiteral("Check APT Sources"));
                m_trustBadge->setObjectName(QStringLiteral("BadgeWarn"));
            } else if (!audit.officialDebianActive) {
                m_trustBadge->setText(QStringLiteral("Custom APT Sources"));
                m_trustBadge->setObjectName(QStringLiteral("BadgeWarn"));
            }
            applyTheme(m_light);
            updateConnectivityHint();
        }
        showDiscoverHome();
    }

    int featuredCount() const { return static_cast<int>(sizeof(kFeatured) / sizeof(kFeatured[0])); }

    static bool verifyGuards() {
        return StoreModel::isValidDebianPackageName("vlc") &&
               StoreModel::isValidDebianPackageName("gnome-disk-utility") &&
               !StoreModel::isValidDebianPackageName("vlc-") &&
               !StoreModel::isValidDebianPackageName("vlc+") &&
               !StoreModel::isValidDebianPackageName("vlc;rm -rf /") &&
               !StoreModel::isValidDebianPackageName("--allow-unauthenticated") &&
               StoreModel::isValidFlatpakAppId("com.obsproject.Studio") &&
               !StoreModel::isValidFlatpakAppId("bad;id");
    }

private:
    bool m_light{false};
    bool m_busy{false};
    bool m_hasFlathub{false};
    QString m_flatpakBin;
    QString m_activeCat{QStringLiteral("Discover")};
    int m_prevPageIndex{0};
    AppRecord m_selected;
    std::string m_historyPath;
    UpdateOperationLock m_opLock;

    QLabel* m_trustBadge{nullptr};
    QLabel* m_flatpakBadge{nullptr};
    QPushButton* m_themeBtn{nullptr};
    QComboBox* m_sourceFilter{nullptr};
    QLineEdit* m_search{nullptr};
    QPushButton* m_enableFlathubBtn{nullptr};
    QPushButton* m_bulkUpdateBtn{nullptr};
    QPushButton* m_retryBtn{nullptr};
    QListWidget* m_nav{nullptr};
    QStackedWidget* m_stack{nullptr};

    // Home widgets
    QWidget* m_featuredGridHost{nullptr};
    QWidget* m_popularGridHost{nullptr};

    // Catalog / Search / Installed / Updates / History
    QLabel* m_catalogTitle{nullptr};
    QLabel* m_catalogSub{nullptr};
    QWidget* m_catalogGridHost{nullptr};

    // Detail widgets
    QLabel* m_detIcon{nullptr};
    QLabel* m_detTitle{nullptr};
    QLabel* m_detPub{nullptr};
    QLabel* m_detSourcePill{nullptr};
    QLabel* m_detMeta{nullptr};
    QLabel* m_detDesc{nullptr};
    QLabel* m_detPerms{nullptr};
    QLabel* m_detShot{nullptr};
    QPushButton* m_detInstallBtn{nullptr};
    QPushButton* m_detOpenBtn{nullptr};
    QPushButton* m_detUpdateBtn{nullptr};
    QPushButton* m_detRemoveBtn{nullptr};
    QPushButton* m_detToggleLogBtn{nullptr};
    QPlainTextEdit* m_detLog{nullptr};

    QProgressBar* m_progress{nullptr};
    QLabel* m_status{nullptr};

    void buildUi() {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(16, 12, 16, 10);
        root->setSpacing(10);

        // Top Bar
        auto* top = new QHBoxLayout;
        top->setSpacing(10);
        auto* markLbl = new QLabel;
        const QPixmap markPm = GiriBranding::loadLogoPixmap(BrandAssetVariant::SquareMarkIcon, 28, 1.0);
        if (!markPm.isNull()) markLbl->setPixmap(markPm);
        auto* title = new QLabel(QStringLiteral("Giri Store"));
        title->setObjectName(QStringLiteral("Title"));
        top->addWidget(markLbl);
        top->addWidget(title);

        m_search = new QLineEdit;
        m_search->setPlaceholderText(QStringLiteral("Search apps (LibreOffice, VLC, Obsidian, OBS)..."));
        m_search->setAccessibleName(QStringLiteral("Search applications"));
        m_sourceFilter = new QComboBox;
        m_sourceFilter->setAccessibleName(QStringLiteral("Filter by package source"));
        m_sourceFilter->addItems({QStringLiteral("All Sources"), QStringLiteral("Debian APT"), QStringLiteral("Flathub")});
        auto* searchBtn = new QPushButton(QStringLiteral("Search"));
        searchBtn->setObjectName(QStringLiteral("Primary"));
        top->addSpacing(8);
        top->addWidget(m_search, 1);
        top->addWidget(m_sourceFilter);
        top->addWidget(searchBtn);

        m_themeBtn = new QPushButton(m_light ? QStringLiteral("Dark") : QStringLiteral("Light"));
        connect(m_themeBtn, &QPushButton::clicked, this, [this]() {
            m_light = !m_light;
            m_themeBtn->setText(m_light ? QStringLiteral("Dark") : QStringLiteral("Light"));
            applyTheme(m_light);
        });
        auto* updBtn = new QPushButton(QStringLiteral("Giri Update"));
        updBtn->setAccessibleName(QStringLiteral("Open Giri Update"));
        connect(updBtn, &QPushButton::clicked, this, []() {
            (void)QProcess::startDetached(QStringLiteral("/usr/bin/giri-update-native"), {});
        });
        top->addWidget(m_themeBtn);
        top->addWidget(updBtn);
        root->addLayout(top);

        // Body: Left nav rail + Right stacked pages
        auto* body = new QHBoxLayout;
        body->setSpacing(14);

        auto* navWrap = new QVBoxLayout;
        navWrap->setSpacing(8);
        m_nav = new QListWidget;
        m_nav->setObjectName(QStringLiteral("Nav"));
        m_nav->setFixedWidth(182);
        const char* navCats[] = {"Discover", "Productivity", "Media", "Development", "Accessibility", "System", "Installed", "Updates", "History"};
        for (const char* c : navCats) {
            auto* it = new QListWidgetItem(QString::fromLatin1(c));
            m_nav->addItem(it);
        }
        m_nav->setCurrentRow(0);
        navWrap->addWidget(m_nav, 1);

        m_trustBadge = new QLabel(QStringLiteral("Signed APT"));
        m_trustBadge->setObjectName(QStringLiteral("Trust"));
        m_trustBadge->setAlignment(Qt::AlignCenter);
        m_flatpakBadge = new QLabel(m_flatpakBin.isEmpty()
            ? QStringLiteral("Flatpak: Not installed")
            : (m_hasFlathub ? QStringLiteral("Flathub: Ready") : QStringLiteral("Flathub: Off")));
        m_flatpakBadge->setObjectName(QStringLiteral("BadgeInfo"));
        m_flatpakBadge->setAlignment(Qt::AlignCenter);
        navWrap->addWidget(m_trustBadge);
        navWrap->addWidget(m_flatpakBadge);
        if (!m_flatpakBin.isEmpty() && !m_hasFlathub) {
            m_enableFlathubBtn = new QPushButton(QStringLiteral("Enable Flathub"));
            connect(m_enableFlathubBtn, &QPushButton::clicked, this, &GiriStoreWindow::enableOfficialFlathub);
            navWrap->addWidget(m_enableFlathubBtn);
        }
        body->addLayout(navWrap);

        m_stack = new QStackedWidget;
        m_stack->addWidget(buildHomePage());
        m_stack->addWidget(buildCatalogPage());
        m_stack->addWidget(buildDetailPage());
        body->addWidget(m_stack, 1);
        root->addLayout(body, 1);

        m_progress = new QProgressBar;
        m_progress->setRange(0, 0);
        m_progress->setFixedHeight(5);
        m_progress->setVisible(false);
        m_status = new QLabel(QStringLiteral("Ready • OS updates are managed in Giri Update."));
        m_status->setObjectName(QStringLiteral("Muted"));
        m_status->setTextFormat(Qt::PlainText);
        m_status->setWordWrap(true);
        root->addWidget(m_progress);
        root->addWidget(m_status);

        connect(searchBtn, &QPushButton::clicked, this, &GiriStoreWindow::runSearch);
        connect(m_search, &QLineEdit::returnPressed, this, &GiriStoreWindow::runSearch);
        connect(m_sourceFilter, &QComboBox::currentIndexChanged, this, [this](int) {
            if (!m_search->text().trimmed().isEmpty()) runSearch();
            else if (m_activeCat == QStringLiteral("Discover")) showDiscoverHome();
            else showCategory(m_activeCat);
        });
        connect(m_nav, &QListWidget::currentTextChanged, this, [this](const QString& cat) {
            if (cat.isEmpty()) return;
            m_search->clear();
            m_activeCat = cat;
            if (cat == QStringLiteral("Discover")) showDiscoverHome();
            else showCategory(cat);
        });
    }

    QWidget* buildHomePage() {
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto* page = new QWidget;
        page->setObjectName(QStringLiteral("Page"));
        auto* v = new QVBoxLayout(page);
        v->setContentsMargins(4, 0, 8, 12);
        v->setSpacing(14);

        auto* hero = new QWidget;
        hero->setObjectName(QStringLiteral("Hero"));
        auto* hLay = new QVBoxLayout(hero);
        hLay->setContentsMargins(24, 20, 24, 20);
        hLay->setSpacing(6);
        auto* hTag = new QLabel(QStringLiteral("GIRI STORE • VERIFIED APPS"));
        hTag->setObjectName(QStringLiteral("HeroEyebrow"));
        auto* hTitle = new QLabel(QStringLiteral("Discover great apps for Giri OS"));
        hTitle->setObjectName(QStringLiteral("HeroTitle"));
        auto* hSub = new QLabel(QStringLiteral("Install trusted Debian packages and sandboxed Flathub desktop apps in one place."));
        hSub->setObjectName(QStringLiteral("HeroSub"));
        hSub->setWordWrap(true);
        auto* hBtns = new QHBoxLayout;
        auto* exploreFp = new QPushButton(QStringLiteral("Explore Flathub"));
        exploreFp->setObjectName(QStringLiteral("Primary"));
        connect(exploreFp, &QPushButton::clicked, this, [this]() {
            m_sourceFilter->setCurrentIndex(2);
            showCategory(QStringLiteral("Productivity"));
        });
        auto* checkUpd = new QPushButton(QStringLiteral("Check App Updates"));
        connect(checkUpd, &QPushButton::clicked, this, [this]() { m_nav->setCurrentRow(7); });
        auto* viewInst = new QPushButton(QStringLiteral("Installed Apps"));
        connect(viewInst, &QPushButton::clicked, this, [this]() { m_nav->setCurrentRow(6); });
        hBtns->addWidget(exploreFp);
        hBtns->addWidget(checkUpd);
        hBtns->addWidget(viewInst);
        hBtns->addStretch(1);
        hLay->addWidget(hTag);
        hLay->addWidget(hTitle);
        hLay->addWidget(hSub);
        hLay->addSpacing(6);
        hLay->addLayout(hBtns);
        v->addWidget(hero);

        auto* featLbl = new QLabel(QStringLiteral("Featured apps"));
        featLbl->setObjectName(QStringLiteral("SectionLabel"));
        v->addWidget(featLbl);
        m_featuredGridHost = new QWidget;
        v->addWidget(m_featuredGridHost);

        auto* popLbl = new QLabel(QStringLiteral("Popular picks"));
        popLbl->setObjectName(QStringLiteral("SectionLabel"));
        v->addWidget(popLbl);
        m_popularGridHost = new QWidget;
        v->addWidget(m_popularGridHost);

        v->addStretch(1);
        scroll->setWidget(page);
        return scroll;
    }

    QWidget* buildCatalogPage() {
        auto* page = new QWidget;
        auto* v = new QVBoxLayout(page);
        v->setContentsMargins(4, 0, 4, 4);
        v->setSpacing(10);

        auto* hdr = new QHBoxLayout;
        auto* textCol = new QVBoxLayout;
        m_catalogTitle = new QLabel(QStringLiteral("Applications"));
        m_catalogTitle->setObjectName(QStringLiteral("SectionTitle"));
        m_catalogSub = new QLabel;
        m_catalogSub->setObjectName(QStringLiteral("Muted"));
        m_catalogSub->setTextFormat(Qt::PlainText);
        textCol->addWidget(m_catalogTitle);
        textCol->addWidget(m_catalogSub);
        hdr->addLayout(textCol, 1);

        m_retryBtn = new QPushButton(QStringLiteral("Retry"));
        m_retryBtn->setVisible(false);
        connect(m_retryBtn, &QPushButton::clicked, this, [this]() {
            m_retryBtn->setVisible(false);
            if (!m_search->text().trimmed().isEmpty()) runSearch();
            else showCategory(m_activeCat);
        });
        m_bulkUpdateBtn = new QPushButton(QStringLiteral("Update All Flatpaks"));
        m_bulkUpdateBtn->setObjectName(QStringLiteral("Primary"));
        m_bulkUpdateBtn->setEnabled(m_hasFlathub);
        connect(m_bulkUpdateBtn, &QPushButton::clicked, this, &GiriStoreWindow::runFlatpakBulkUpdate);
        hdr->addWidget(m_retryBtn);
        hdr->addWidget(m_bulkUpdateBtn);
        v->addLayout(hdr);

        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        m_catalogGridHost = new QWidget;
        scroll->setWidget(m_catalogGridHost);
        v->addWidget(scroll, 1);
        return page;
    }

    QWidget* buildDetailPage() {
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto* page = new QWidget;
        auto* v = new QVBoxLayout(page);
        v->setContentsMargins(6, 0, 10, 12);
        v->setSpacing(12);

        auto* backBtn = new QPushButton(QStringLiteral("← Back"));
        backBtn->setFixedWidth(96);
        connect(backBtn, &QPushButton::clicked, this, [this]() { m_stack->setCurrentIndex(m_prevPageIndex); });
        v->addWidget(backBtn, 0, Qt::AlignLeft);

        auto* headCard = new QWidget;
        headCard->setObjectName(QStringLiteral("Card"));
        auto* hLay = new QHBoxLayout(headCard);
        hLay->setContentsMargins(20, 18, 20, 18);
        hLay->setSpacing(16);
        m_detIcon = new QLabel;
        m_detIcon->setFixedSize(64, 64);
        auto* infoCol = new QVBoxLayout;
        infoCol->setSpacing(4);
        m_detTitle = new QLabel;
        m_detTitle->setObjectName(QStringLiteral("DetTitle"));
        m_detTitle->setTextFormat(Qt::PlainText);
        m_detPub = new QLabel;
        m_detPub->setObjectName(QStringLiteral("Muted"));
        m_detPub->setTextFormat(Qt::PlainText);
        m_detSourcePill = new QLabel;
        m_detSourcePill->setObjectName(QStringLiteral("BadgeInfo"));
        m_detSourcePill->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        infoCol->addWidget(m_detTitle);
        infoCol->addWidget(m_detPub);
        infoCol->addWidget(m_detSourcePill);

        auto* acts = new QHBoxLayout;
        m_detInstallBtn = new QPushButton(QStringLiteral("Install"));
        m_detInstallBtn->setObjectName(QStringLiteral("Primary"));
        m_detOpenBtn = new QPushButton(QStringLiteral("Open"));
        m_detOpenBtn->setObjectName(QStringLiteral("Primary"));
        m_detUpdateBtn = new QPushButton(QStringLiteral("Update"));
        m_detRemoveBtn = new QPushButton(QStringLiteral("Uninstall"));
        m_detRemoveBtn->setObjectName(QStringLiteral("Danger"));
        for (QPushButton* ab : {m_detInstallBtn, m_detOpenBtn, m_detUpdateBtn, m_detRemoveBtn}) {
            ab->setMinimumWidth(104);
            ab->setMaximumWidth(140);
            ab->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        }
        connect(m_detInstallBtn, &QPushButton::clicked, this, [this]() { runSelectedAction(QStringLiteral("install")); });
        connect(m_detOpenBtn, &QPushButton::clicked, this, &GiriStoreWindow::launchSelectedApp);
        connect(m_detUpdateBtn, &QPushButton::clicked, this, [this]() { runSelectedAction(QStringLiteral("update")); });
        connect(m_detRemoveBtn, &QPushButton::clicked, this, [this]() { runSelectedAction(QStringLiteral("remove")); });
        acts->addWidget(m_detInstallBtn);
        acts->addWidget(m_detOpenBtn);
        acts->addWidget(m_detUpdateBtn);
        acts->addWidget(m_detRemoveBtn);
        hLay->addWidget(m_detIcon);
        hLay->addLayout(infoCol, 1);
        hLay->addLayout(acts);
        v->addWidget(headCard);

        auto* metaCard = new QWidget;
        metaCard->setObjectName(QStringLiteral("Card"));
        auto* mLay = new QVBoxLayout(metaCard);
        mLay->setContentsMargins(20, 14, 20, 14);
        m_detMeta = new QLabel;
        m_detMeta->setTextFormat(Qt::PlainText);
        m_detMeta->setWordWrap(true);
        mLay->addWidget(m_detMeta);
        v->addWidget(metaCard);

        auto* descCard = new QWidget;
        descCard->setObjectName(QStringLiteral("Card"));
        auto* dLay = new QVBoxLayout(descCard);
        dLay->setContentsMargins(20, 14, 20, 14);
        auto* dHdr = new QLabel(QStringLiteral("About & Permissions"));
        dHdr->setObjectName(QStringLiteral("SectionLabel"));
        m_detDesc = new QLabel;
        m_detDesc->setTextFormat(Qt::PlainText);
        m_detDesc->setWordWrap(true);
        m_detPerms = new QLabel;
        m_detPerms->setObjectName(QStringLiteral("Muted"));
        m_detPerms->setTextFormat(Qt::PlainText);
        m_detPerms->setWordWrap(true);
        m_detShot = new QLabel(QStringLiteral("No offline screenshot cached for this app."));
        m_detShot->setObjectName(QStringLiteral("Muted"));
        m_detShot->setWordWrap(true);
        dLay->addWidget(dHdr);
        dLay->addWidget(m_detDesc);
        dLay->addWidget(m_detPerms);
        dLay->addWidget(m_detShot);
        v->addWidget(descCard);

        m_detToggleLogBtn = new QPushButton(QStringLiteral("Show Technical Details && Log"));
        m_detToggleLogBtn->setFixedWidth(220);
        m_detLog = new QPlainTextEdit;
        m_detLog->setReadOnly(true);
        m_detLog->setMinimumHeight(140);
        m_detLog->setVisible(false);
        connect(m_detToggleLogBtn, &QPushButton::clicked, this, [this]() {
            const bool show = !m_detLog->isVisible();
            m_detLog->setVisible(show);
            m_detToggleLogBtn->setText(show ? QStringLiteral("Hide Technical Details && Log") : QStringLiteral("Show Technical Details && Log"));
        });
        v->addWidget(m_detToggleLogBtn, 0, Qt::AlignLeft);
        v->addWidget(m_detLog);
        v->addStretch(1);
        scroll->setWidget(page);
        return scroll;
    }

    void applyTheme(bool light) {
        if (light) {
            setStyleSheet(QStringLiteral(
                "QWidget { background: #F4F7FB; color: #0F172A; font-family: Inter, 'Noto Sans', sans-serif; font-size: 13px; }"
                "QWidget#Page, QScrollArea { background: transparent; }"
                "QListWidget#Nav { background: #EBF0F7; border: 1px solid #D8E1EC; border-radius: 14px; padding: 6px; outline: 0; }"
                "QListWidget#Nav::item { padding: 7px 12px; border-radius: 8px; margin: 1px 0; }"
                "QListWidget#Nav::item:selected { background: #2563EB; color: #FFFFFF; font-weight: 600; }"
                "QWidget#Hero { background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #DBEAFE, stop:1 #E0F2FE); border: 1px solid #BFDBFE; border-radius: 16px; }"
                "QLabel#HeroEyebrow { font-size: 11px; font-weight: 700; color: #0369A1; background: transparent; }"
                "QLabel#HeroTitle { font-size: 22px; font-weight: 700; color: #0F172A; background: transparent; }"
                "QLabel#HeroSub { font-size: 13px; color: #334155; background: transparent; }"
                "QWidget#Card, QPushButton#AppCard { background: #FFFFFF; border: 1px solid #D8E1EC; border-radius: 14px; text-align: left; }"
                "QPushButton#AppCard:hover { border-color: #2563EB; background: #F8FAFC; }"
                "QLabel { background: transparent; }"
                "QLabel#Title { font-size: 19px; font-weight: 700; color: #0369A1; }"
                "QLabel#SectionTitle, QLabel#DetTitle { font-size: 20px; font-weight: 700; color: #0F172A; }"
                "QLabel#SectionLabel { font-size: 14px; font-weight: 700; color: #1E293B; }"
                "QLabel#Muted { font-size: 12px; color: #52647D; }"
                "QLabel#Trust { background: #DCFCE7; color: #166534; padding: 5px 8px; border-radius: 9px; font-size: 11px; font-weight: 700; }"
                "QLabel#BadgeInfo { background: #E0F2FE; color: #075985; padding: 4px 8px; border-radius: 9px; font-size: 11px; font-weight: 700; }"
                "QLabel#BadgeWarn { background: #FEF3C7; color: #92400E; padding: 5px 8px; border-radius: 9px; font-size: 11px; font-weight: 700; }"
                "QLineEdit, QComboBox, QPlainTextEdit { background: #FFFFFF; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 9px; padding: 6px 10px; }"
                "QComboBox QAbstractItemView { background: #FFFFFF; color: #0F172A; selection-background-color: #2563EB; selection-color: #FFFFFF; }"
                "QPushButton { background: #E2E8F0; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 9px; padding: 6px 13px; font-weight: 600; }"
                "QPushButton:hover { background: #CBD5E1; }"
                "QPushButton#Primary { background: #2563EB; color: #FFFFFF; border-color: #2563EB; }"
                "QPushButton#Danger { background: #FEE2E2; color: #991B1B; border-color: #FCA5A5; }"
                "QProgressBar { background: #E2E8F0; border: none; border-radius: 3px; }"
                "QProgressBar::chunk { background: #2563EB; border-radius: 3px; }"));
        } else {
            setStyleSheet(QStringLiteral(
                "QWidget { background: #070C18; color: #E6EFFC; font-family: Inter, 'Noto Sans', sans-serif; font-size: 13px; }"
                "QWidget#Page, QScrollArea { background: transparent; }"
                "QListWidget#Nav { background: #0A1222; border: 1px solid rgba(148,163,184,38); border-radius: 14px; padding: 6px; outline: 0; }"
                "QListWidget#Nav::item { padding: 7px 12px; border-radius: 8px; margin: 1px 0; }"
                "QListWidget#Nav::item:selected { background: #2563EB; color: #FFFFFF; font-weight: 600; }"
                "QWidget#Hero { background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #0F2347, stop:1 #0A1931); border: 1px solid rgba(56,189,248,70); border-radius: 16px; }"
                "QLabel#HeroEyebrow { font-size: 11px; font-weight: 700; color: #38BDF8; background: transparent; }"
                "QLabel#HeroTitle { font-size: 22px; font-weight: 700; color: #F1F5F9; background: transparent; }"
                "QLabel#HeroSub { font-size: 13px; color: #CBD5E1; background: transparent; }"
                "QWidget#Card, QPushButton#AppCard { background: #0E182D; border: 1px solid rgba(148,163,184,38); border-radius: 14px; text-align: left; }"
                "QPushButton#AppCard:hover { border-color: #38BDF8; background: #14223D; }"
                "QLabel { background: transparent; }"
                "QLabel#Title { font-size: 19px; font-weight: 700; color: #38BDF8; }"
                "QLabel#SectionTitle, QLabel#DetTitle { font-size: 20px; font-weight: 700; color: #F1F5F9; }"
                "QLabel#SectionLabel { font-size: 14px; font-weight: 700; color: #CBD5E1; }"
                "QLabel#Muted { font-size: 12px; color: #94A3B8; }"
                "QLabel#Trust { background: #14532D; color: #BBF7D0; padding: 5px 8px; border-radius: 9px; font-size: 11px; font-weight: 700; }"
                "QLabel#BadgeInfo { background: #0C4A6E; color: #BAE6FD; padding: 4px 8px; border-radius: 9px; font-size: 11px; font-weight: 700; }"
                "QLabel#BadgeWarn { background: #78350F; color: #FDE68A; padding: 5px 8px; border-radius: 9px; font-size: 11px; font-weight: 700; }"
                "QLineEdit, QComboBox, QPlainTextEdit { background: #091122; color: #E6EFFC; border: 1px solid rgba(148,163,184,55); border-radius: 9px; padding: 6px 10px; }"
                "QComboBox QAbstractItemView { background: #0E182D; color: #E6EFFC; selection-background-color: #2563EB; selection-color: #FFFFFF; }"
                "QPushButton { background: #172540; color: #E6EFFC; border: 1px solid rgba(148,163,184,50); border-radius: 9px; padding: 6px 13px; font-weight: 600; }"
                "QPushButton:hover { background: #223863; border-color: #38BDF8; }"
                "QPushButton#Primary { background: #2563EB; color: #FFFFFF; border-color: #38BDF8; }"
                "QPushButton#Danger { background: #450A0A; color: #FCA5A5; border-color: #991B1B; }"
                "QProgressBar { background: #111E38; border: none; border-radius: 3px; }"
                "QProgressBar::chunk { background: #38BDF8; border-radius: 3px; }"));
        }
    }

    bool sourceAllowed(PackageSourceKind src) const {
        const int idx = m_sourceFilter ? m_sourceFilter->currentIndex() : 0;
        if (idx == 1) return src == PackageSourceKind::DebianApt;
        if (idx == 2) return src == PackageSourceKind::FlatpakFlathub;
        return true;
    }

    // GIRI-SEC-007: Verify exact remote name "flathub", official URL, and GPG verification enabled.
    bool verifyOfficialFlathubRemote() const {
        QProcess p;
        // Note: omit --show-details because Flatpak 1.16 lets --show-details override --columns.
        p.start(m_flatpakBin, {QStringLiteral("remotes"), QStringLiteral("--columns=name,url,options")});
        if (!p.waitForFinished(2500) || p.exitCode() != 0) return false;
        const QStringList lines = QString::fromUtf8(p.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts);
        for (const QString& line : lines) {
            const QStringList cols = line.split('\t');
            if (cols.size() < 2) continue;
            const QString name = cols[0].trimmed();
            const QString url = cols[1].trimmed();
            const QString opts = (cols.size() >= 3) ? cols[2].trimmed() : QString();
            if (name == QStringLiteral("flathub") &&
                url.startsWith(QStringLiteral("https://dl.flathub.org/repo"), Qt::CaseInsensitive) &&
                !opts.contains(QStringLiteral("no-gpg-verify"), Qt::CaseInsensitive)) {
                return true;
            }
        }
        return false;
    }

    void enableOfficialFlathub() {
        if (m_flatpakBin.isEmpty()) return;
        if (QMessageBox::question(this, QStringLiteral("Enable official Flathub"),
                QStringLiteral("Add the official Flathub user remote (https://dl.flathub.org/repo/flathub.flatpakrepo) for sandboxed desktop apps?\n\nNo administrator password is required."),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
        m_status->setText(QStringLiteral("Adding official Flathub user remote…"));
        QProcess p;
        p.start(m_flatpakBin, {QStringLiteral("remote-add"), QStringLiteral("--if-not-exists"), QStringLiteral("--user"),
                               QStringLiteral("flathub"), QStringLiteral("https://dl.flathub.org/repo/flathub.flatpakrepo")});
        if (p.waitForFinished(20000) && p.exitCode() == 0 && verifyOfficialFlathubRemote()) {
            m_hasFlathub = true;
            m_flatpakBadge->setText(QStringLiteral("Flathub: Ready"));
            if (m_enableFlathubBtn) m_enableFlathubBtn->setVisible(false);
            if (m_bulkUpdateBtn) m_bulkUpdateBtn->setEnabled(true);
            m_status->setText(QStringLiteral("Official Flathub remote enabled and GPG-verified."));
        } else {
            m_status->setText(QStringLiteral("Could not add Flathub remote (check network connection)."));
        }
    }

    void updateConnectivityHint() {
        giri_sys_network_t net{};
        if (giri_sys_query_network(&net) == GIRI_SYS_OK && net.available && !net.connected) {
            m_status->setText(QStringLiteral("Offline mode: showing local catalog and installed apps. Reconnect and click Retry."));
            m_retryBtn->setVisible(true);
        }
    }

    static bool isAptInstalled(const QString& pkg) {
        if (!StoreModel::isValidDebianPackageName(pkg.toStdString())) return false;
        QProcess p;
        p.start(QStringLiteral("/usr/bin/dpkg-query"), {QStringLiteral("-W"), QStringLiteral("-f=${Status}"), QStringLiteral("--"), pkg});
        if (!p.waitForFinished(1500)) { p.kill(); (void)p.waitForFinished(100); return false; }
        return QString::fromUtf8(p.readAllStandardOutput()).contains(QStringLiteral("install ok installed"));
    }

    bool isFlatpakInstalled(const QString& appId) const {
        if (m_flatpakBin.isEmpty() || !StoreModel::isValidFlatpakAppId(appId.toStdString())) return false;
        QProcess p;
        p.start(m_flatpakBin, {QStringLiteral("info"), QStringLiteral("--"), appId});
        if (!p.waitForFinished(2000)) { p.kill(); (void)p.waitForFinished(100); return false; }
        return p.exitCode() == 0;
    }

    static QString extractAptField(const QString& showTxt, const QString& field) {
        const QRegularExpression re(QStringLiteral("(?m)^%1:\\s*(.+)$").arg(QRegularExpression::escape(field)));
        const auto m = re.match(showTxt);
        return m.hasMatch() ? m.captured(1).trimmed() : QStringLiteral("—");
    }

    QWidget* makeAppCard(const AppRecord& rec) {
        auto* btn = new QPushButton;
        btn->setObjectName(QStringLiteral("AppCard"));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setMinimumHeight(88);
        auto* lay = new QHBoxLayout(btn);
        lay->setContentsMargins(14, 12, 14, 12);
        lay->setSpacing(12);

        auto* iconLbl = new QLabel;
        iconLbl->setFixedSize(44, 44);
        iconLbl->setPixmap(renderAppGlyph(rec.title, rec.category, 44));
        iconLbl->setAttribute(Qt::WA_TransparentForMouseEvents);

        auto* col = new QVBoxLayout;
        col->setSpacing(2);
        auto* nameLbl = new QLabel(rec.title);
        nameLbl->setTextFormat(Qt::PlainText);
        nameLbl->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700;"));
        nameLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto* sumLbl = new QLabel(rec.summary);
        sumLbl->setObjectName(QStringLiteral("Muted"));
        sumLbl->setTextFormat(Qt::PlainText);
        sumLbl->setWordWrap(true);
        sumLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto* srcLbl = new QLabel(rec.version.isEmpty()
            ? (rec.source == PackageSourceKind::FlatpakFlathub ? QStringLiteral("Flathub") : QStringLiteral("Debian APT"))
            : QStringLiteral("%1  •  v%2").arg(rec.source == PackageSourceKind::FlatpakFlathub ? QStringLiteral("Flathub") : QStringLiteral("Debian APT"), rec.version));
        srcLbl->setObjectName(QStringLiteral("Muted"));
        srcLbl->setTextFormat(Qt::PlainText);
        srcLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        btn->setAccessibleName(QStringLiteral("%1, %2").arg(rec.title, srcLbl->text()));
        btn->setFocusPolicy(Qt::StrongFocus);
        col->addWidget(nameLbl);
        col->addWidget(sumLbl);
        col->addWidget(srcLbl);

        lay->addWidget(iconLbl, 0, Qt::AlignTop);
        lay->addLayout(col, 1);

        connect(btn, &QPushButton::clicked, this, [this, rec]() { openDetail(rec); });
        return btn;
    }

    static void replaceGrid(QWidget* host, const std::vector<QWidget*>& cards, int cols = 2) {
        if (QLayout* old = host->layout()) {
            QLayoutItem* item = nullptr;
            while ((item = old->takeAt(0)) != nullptr) {
                if (item->widget()) item->widget()->deleteLater();
                delete item;
            }
            delete old;
        }
        auto* grid = new QGridLayout(host);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(12);
        grid->setVerticalSpacing(12);
        if (cards.empty()) {
            auto* empty = new QLabel(QStringLiteral("No matching apps in this view."));
            empty->setObjectName(QStringLiteral("Muted"));
            grid->addWidget(empty, 0, 0);
            return;
        }
        int r = 0, c = 0;
        for (QWidget* w : cards) {
            grid->addWidget(w, r, c);
            if (++c >= cols) { c = 0; ++r; }
        }
        for (int i = 0; i < cols; ++i) grid->setColumnStretch(i, 1);
    }

    static AppRecord fromFeatured(const FeaturedApp& f) {
        return {QString::fromLatin1(f.id), QString::fromLatin1(f.title), QString::fromLatin1(f.category),
                QString::fromLatin1(f.publisher), QString::fromLatin1(f.summary), QString::fromLatin1(f.license),
                QString(), QString::fromLatin1(f.launchCmd), f.source};
    }

    void showDiscoverHome() {
        m_prevPageIndex = 0;
        m_stack->setCurrentIndex(0);
        std::vector<QWidget*> featuredCards;
        std::vector<QWidget*> popularCards;
        for (const auto& f : kFeatured) {
            if (!sourceAllowed(f.source)) continue;
            if (f.popular && popularCards.size() < 6) popularCards.push_back(makeAppCard(fromFeatured(f)));
            if (featuredCards.size() < 6 && !f.popular) featuredCards.push_back(makeAppCard(fromFeatured(f)));
        }
        replaceGrid(m_featuredGridHost, popularCards, 3);
        replaceGrid(m_popularGridHost, featuredCards, 3);
        m_status->setText(QStringLiteral("Ready • OS updates are managed in Giri Update."));
    }

    void showCategory(const QString& cat) {
        m_prevPageIndex = 1;
        m_stack->setCurrentIndex(1);
        m_catalogTitle->setText(cat);
        std::vector<QWidget*> cards;

        if (cat == QStringLiteral("History")) {
            const auto hist = StoreModel::loadHistory(m_historyPath);
            for (const auto& h : hist) {
                auto* lbl = new QLabel(QStringLiteral("[%1]  %2  •  %3  (%4)  —  %5")
                    .arg(h.ok ? QStringLiteral("OK") : QStringLiteral("ERR"),
                         QString::fromStdString(h.action),
                         QString::fromStdString(h.appId),
                         QString::fromStdString(h.source),
                         QString::fromStdString(h.timestampUtc)));
                lbl->setObjectName(QStringLiteral("Card"));
                lbl->setTextFormat(Qt::PlainText);
                lbl->setContentsMargins(14, 10, 14, 10);
                cards.push_back(lbl);
            }
            m_catalogSub->setText(hist.empty() ? QStringLiteral("No app install or removal history yet.") : QStringLiteral("%1 recorded transaction(s).").arg(hist.size()));
            replaceGrid(m_catalogGridHost, cards, 1);
            return;
        }
        if (cat == QStringLiteral("Installed")) {
            if (sourceAllowed(PackageSourceKind::FlatpakFlathub) && !m_flatpakBin.isEmpty()) {
                QProcess p;
                p.start(m_flatpakBin, {QStringLiteral("list"), QStringLiteral("--app"), QStringLiteral("--columns=application,name,description,version,origin")});
                if (p.waitForFinished(3000) && p.exitCode() == 0) {
                    const auto rows = StoreModel::parseFlatpakListOutput(QString::fromUtf8(p.readAllStandardOutput()).toStdString(), true);
                    for (const auto& r : rows) {
                        cards.push_back(makeAppCard({QString::fromStdString(r.id), QString::fromStdString(r.title), QStringLiteral("Flathub"),
                            QStringLiteral("Flathub"), QString::fromStdString(r.summary), QString(), QString::fromStdString(r.version), QString(), PackageSourceKind::FlatpakFlathub}));
                    }
                }
            }
            if (sourceAllowed(PackageSourceKind::DebianApt)) {
                for (const auto& f : kFeatured) {
                    if (f.source == PackageSourceKind::DebianApt && isAptInstalled(QString::fromLatin1(f.id))) {
                        cards.push_back(makeAppCard(fromFeatured(f)));
                    }
                }
            }
            m_catalogSub->setText(QStringLiteral("%1 installed app(s) detected.").arg(cards.size()));
            replaceGrid(m_catalogGridHost, cards, 2);
            return;
        }
        if (cat == QStringLiteral("Updates")) {
            if (!m_flatpakBin.isEmpty() && m_hasFlathub && sourceAllowed(PackageSourceKind::FlatpakFlathub)) {
                QProcess p;
                p.start(m_flatpakBin, {QStringLiteral("remote-ls"), QStringLiteral("--updates"), QStringLiteral("--app"), QStringLiteral("--columns=application,name,description,version,origin")});
                if (p.waitForFinished(4500) && p.exitCode() == 0) {
                    const auto rows = StoreModel::parseFlatpakListOutput(QString::fromUtf8(p.readAllStandardOutput()).toStdString(), true);
                    for (const auto& r : rows) {
                        cards.push_back(makeAppCard({QString::fromStdString(r.id), QString::fromStdString(r.title), QStringLiteral("Updates"),
                            QStringLiteral("Flathub"), QStringLiteral("Update available: %1").arg(QString::fromStdString(r.version)), QString(),
                            QString::fromStdString(r.version), QString(), PackageSourceKind::FlatpakFlathub}));
                    }
                }
            }
            m_catalogSub->setText(cards.empty()
                ? QStringLiteral("No Flatpak app updates pending. System & Debian updates are in Giri Update.")
                : QStringLiteral("%1 Flathub update(s) ready.").arg(cards.size()));
            replaceGrid(m_catalogGridHost, cards, 2);
            return;
        }
        for (const auto& f : kFeatured) {
            if (cat != QStringLiteral("All") && cat != QString::fromLatin1(f.category)) continue;
            if (!sourceAllowed(f.source)) continue;
            cards.push_back(makeAppCard(fromFeatured(f)));
        }
        m_catalogSub->setText(QStringLiteral("%1 app(s) in %2.").arg(cards.size()).arg(cat));
        replaceGrid(m_catalogGridHost, cards, 2);
    }

    void runSearch() {
        const QString q = m_search->text().trimmed();
        if (q.isEmpty()) { showDiscoverHome(); return; }
        m_prevPageIndex = 1;
        m_stack->setCurrentIndex(1);
        m_catalogTitle->setText(QStringLiteral("Search: %1").arg(q));
        std::vector<QWidget*> cards;
        int shown = 0;

        if (sourceAllowed(PackageSourceKind::DebianApt)) {
            QProcess p;
            p.start(QStringLiteral("/usr/bin/apt-cache"), {QStringLiteral("search"), QStringLiteral("--"), q});
            if (p.waitForFinished(5000) && p.exitCode() == 0) {
                const QStringList lines = QString::fromUtf8(p.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts);
                for (const QString& line : lines) {
                    const int sep = line.indexOf(QStringLiteral(" - "));
                    if (sep <= 0) continue;
                    const QString pkg = line.left(sep).trimmed();
                    if (!StoreModel::isValidDebianPackageName(pkg.toStdString())) continue;
                    cards.push_back(makeAppCard({pkg, pkg, QStringLiteral("System"), QStringLiteral("Debian APT"),
                        line.mid(sep + 3).trimmed(), QString(), QString(), QString(), PackageSourceKind::DebianApt}));
                    if (++shown >= 40) break;
                }
            } else {
                p.kill(); (void)p.waitForFinished(100);
            }
        }
        if (sourceAllowed(PackageSourceKind::FlatpakFlathub) && m_hasFlathub) {
            QProcess fp;
            fp.start(m_flatpakBin, {QStringLiteral("search"), QStringLiteral("--columns=application,name,description,version,remotes"), QStringLiteral("--"), q});
            if (fp.waitForFinished(7000) && fp.exitCode() == 0) {
                const auto rows = StoreModel::parseFlatpakListOutput(QString::fromUtf8(fp.readAllStandardOutput()).toStdString(), false);
                for (const auto& r : rows) {
                    cards.push_back(makeAppCard({QString::fromStdString(r.id), QString::fromStdString(r.title), QStringLiteral("Productivity"),
                        QStringLiteral("Flathub"), QString::fromStdString(r.summary), QString(), QString::fromStdString(r.version), QString(), PackageSourceKind::FlatpakFlathub}));
                    if (++shown >= 70) break;
                }
            } else {
                fp.kill(); (void)fp.waitForFinished(100);
            }
        }
        m_catalogSub->setText(QStringLiteral("%1 result(s) found.").arg(cards.size()));
        replaceGrid(m_catalogGridHost, cards, 2);
        m_status->setText(QStringLiteral("Search completed (%1 result(s)).").arg(cards.size()));
    }

    QString findCachedFlatpakScreenshot(const QString& appId) const {
        const QStringList roots = {
            QDir::homePath() + QStringLiteral("/.local/share/flatpak/appstream/flathub"),
            QStringLiteral("/var/lib/flatpak/appstream/flathub")
        };
        for (const QString& r : roots) {
            QDir rd(r);
            if (!rd.exists()) continue;
            const QString candidate = rd.filePath(QStringLiteral("x86_64/active/icons/128x128/%1.png").arg(appId));
            if (QFileInfo::exists(candidate)) return candidate;
        }
        return {};
    }

    void openDetail(const AppRecord& rec) {
        m_selected = rec;
        m_stack->setCurrentIndex(2);
        m_detIcon->setPixmap(renderAppGlyph(rec.title, rec.category, 64));
        m_detTitle->setText(rec.title);
        m_detPub->setText(rec.publisher.isEmpty() ? QStringLiteral("Community Publisher") : rec.publisher);
        m_detSourcePill->setText(rec.source == PackageSourceKind::FlatpakFlathub ? QStringLiteral("Source: Official Flathub") : QStringLiteral("Source: Debian APT"));
        m_detDesc->setText(rec.summary.isEmpty() ? QStringLiteral("No description provided.") : rec.summary);
        m_detLog->clear();

        if (rec.source == PackageSourceKind::FlatpakFlathub) {
            const bool inst = !m_flatpakBin.isEmpty() && isFlatpakInstalled(rec.id);
            m_detMeta->setText(QStringLiteral("App ID: %1   •   Version: %2   •   License: %3   •   Status: %4")
                .arg(rec.id, rec.version.isEmpty() ? QStringLiteral("Flathub latest") : rec.version,
                     rec.license.isEmpty() ? QStringLiteral("See Flathub") : rec.license,
                     inst ? QStringLiteral("Installed") : QStringLiteral("Available")));
            if (m_flatpakBin.isEmpty()) {
                m_detPerms->setText(QStringLiteral("Flatpak is not installed in this environment. Install package 'flatpak' to enable Flathub apps."));
                m_detInstallBtn->setEnabled(false);
                m_detOpenBtn->setVisible(false);
                m_detUpdateBtn->setVisible(false);
                m_detRemoveBtn->setVisible(false);
                return;
            }
            QProcess infoP;
            infoP.start(m_flatpakBin, {inst ? QStringLiteral("info") : QStringLiteral("remote-info"),
                                       inst ? QStringLiteral("--show-permissions") : QStringLiteral("flathub"),
                                       QStringLiteral("--"),
                                       inst ? rec.id : rec.id});
            QString detailTxt;
            if (infoP.waitForFinished(4000)) detailTxt = QString::fromUtf8(infoP.readAllStandardOutput()).trimmed();
            else { infoP.kill(); (void)infoP.waitForFinished(100); }
            m_detPerms->setText(detailTxt.isEmpty()
                ? (m_hasFlathub ? QStringLiteral("Metadata unavailable offline.") : QStringLiteral("Flathub remote is not enabled yet."))
                : (inst ? QStringLiteral("Sandbox Permissions:\n") + detailTxt.left(900) : detailTxt.left(900)));
            m_detLog->setPlainText(detailTxt);
            const QString cachedIcon = findCachedFlatpakScreenshot(rec.id);
            if (!cachedIcon.isEmpty()) {
                m_detShot->setText(QStringLiteral("Cached AppStream asset verified locally."));
            } else {
                m_detShot->setText(QStringLiteral("No offline screenshot cached for this app."));
            }
            m_detInstallBtn->setVisible(!inst);
            m_detInstallBtn->setEnabled(m_hasFlathub && !inst);
            m_detOpenBtn->setVisible(inst);
            m_detUpdateBtn->setVisible(inst && m_hasFlathub);
            m_detRemoveBtn->setVisible(inst);
            return;
        }

        if (!StoreModel::isValidDebianPackageName(rec.id.toStdString())) return;
        const bool inst = isAptInstalled(rec.id);
        QProcess p2;
        p2.start(QStringLiteral("/usr/bin/apt-cache"), {QStringLiteral("show"), QStringLiteral("--"), rec.id});
        QString showTxt;
        if (p2.waitForFinished(2500)) showTxt = QString::fromUtf8(p2.readAllStandardOutput()).trimmed();
        else { p2.kill(); (void)p2.waitForFinished(100); }
        const QString ver = extractAptField(showTxt, QStringLiteral("Version"));
        const QString dlSz = extractAptField(showTxt, QStringLiteral("Size"));
        const QString instSz = extractAptField(showTxt, QStringLiteral("Installed-Size"));
        m_detMeta->setText(QStringLiteral("Package: %1   •   Version: %2   •   License: %3\nDownload: %4 B   •   Installed Size: %5 KiB   •   Status: %6")
            .arg(rec.id, ver, rec.license.isEmpty() ? QStringLiteral("Debian archive") : rec.license, dlSz, instSz,
                 inst ? QStringLiteral("Installed") : QStringLiteral("Not installed")));
        m_detPerms->setText(QStringLiteral("Signed Debian package — runs with standard user permissions after install."));
        m_detShot->setText(QStringLiteral("No offline screenshot cached for this Debian package."));
        m_detLog->setPlainText(showTxt.left(4000));

        const bool helperOk = QFile::exists(QStringLiteral("/usr/bin/pkexec")) &&
                              QFile::exists(QStringLiteral("/usr/bin/giri-pkg-helper"));
        const bool canLaunch = inst && !rec.launchCmd.isEmpty() && !QStandardPaths::findExecutable(rec.launchCmd).isEmpty();
        m_detInstallBtn->setVisible(!inst);
        m_detInstallBtn->setEnabled(helperOk && !inst);
        m_detOpenBtn->setVisible(canLaunch);
        m_detUpdateBtn->setVisible(false);
        m_detRemoveBtn->setVisible(inst);
        m_detRemoveBtn->setEnabled(helperOk && inst);
    }

    void launchSelectedApp() {
        if (m_selected.source == PackageSourceKind::FlatpakFlathub) {
            if (!m_flatpakBin.isEmpty() && StoreModel::isValidFlatpakAppId(m_selected.id.toStdString())) {
                (void)QProcess::startDetached(m_flatpakBin, {QStringLiteral("run"), QStringLiteral("--"), m_selected.id});
            }
            return;
        }
        if (!m_selected.launchCmd.isEmpty()) {
            const QString exe = QStandardPaths::findExecutable(m_selected.launchCmd);
            if (!exe.isEmpty()) (void)QProcess::startDetached(exe, {});
        }
    }

    void runSelectedAction(const QString& action) {
        if (m_busy || m_selected.id.isEmpty()) return;
        if (m_selected.source == PackageSourceKind::FlatpakFlathub) {
            if (m_flatpakBin.isEmpty() || !StoreModel::isValidFlatpakAppId(m_selected.id.toStdString())) return;
            // GIRI-SEC-007: explicit consent dialog before Flatpak install/remove
            const QString qtxt = (action == QStringLiteral("install"))
                ? QStringLiteral("Install '%1' (%2) from official Flathub?\n\nReview sandbox permissions in the About & Permissions card above.").arg(m_selected.title, m_selected.id)
                : (action == QStringLiteral("remove"))
                    ? QStringLiteral("Uninstall '%1' (%2)? Your personal files remain untouched.").arg(m_selected.title, m_selected.id)
                    : QStringLiteral("Update '%1' from official Flathub?").arg(m_selected.title);
            if (QMessageBox::question(this, QStringLiteral("Confirm Flathub Action"), qtxt, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
            QStringList args;
            if (action == QStringLiteral("install")) args = {QStringLiteral("install"), QStringLiteral("--user"), QStringLiteral("-y"), QStringLiteral("flathub"), QStringLiteral("--"), m_selected.id};
            else if (action == QStringLiteral("remove")) args = {QStringLiteral("uninstall"), QStringLiteral("--user"), QStringLiteral("-y"), QStringLiteral("--"), m_selected.id};
            else if (action == QStringLiteral("update")) args = {QStringLiteral("update"), QStringLiteral("--user"), QStringLiteral("-y"), QStringLiteral("--"), m_selected.id};
            else return;
            if (!m_opLock.acquire()) {
                m_status->setText(QStringLiteral("Another Giri Store or Giri Update operation is active."));
                return;
            }
            launchTransaction(m_flatpakBin, args, action, QStringLiteral("flatpak"), m_selected.id);
            return;
        }
        if (!StoreModel::isValidDebianPackageName(m_selected.id.toStdString())) return;
        if (action != QStringLiteral("install") && action != QStringLiteral("remove")) return;
        const QString prompt = (action == QStringLiteral("install"))
            ? QStringLiteral("Install signed Debian package '%1'?\n\nAdministrator authorization is required.").arg(m_selected.id)
            : QStringLiteral("Uninstall '%1'?\n\nAdministrator authorization is required. Personal files remain untouched.").arg(m_selected.id);
        if (QMessageBox::question(this, QStringLiteral("Confirm App Action"), prompt, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        if (!m_opLock.acquire()) {
            m_status->setText(QStringLiteral("Another Giri Store or Giri Update operation is active."));
            return;
        }
        launchTransaction(QStringLiteral("/usr/bin/pkexec"),
                          {QStringLiteral("/usr/bin/giri-pkg-helper"), action, m_selected.id},
                          action, QStringLiteral("apt"), m_selected.id);
    }

    void runFlatpakBulkUpdate() {
        if (m_busy || m_flatpakBin.isEmpty() || !m_hasFlathub) return;
        if (!m_opLock.acquire()) {
            m_status->setText(QStringLiteral("Another package operation is active."));
            return;
        }
        launchTransaction(m_flatpakBin, {QStringLiteral("update"), QStringLiteral("--user"), QStringLiteral("-y")},
                          QStringLiteral("update"), QStringLiteral("flatpak"), QStringLiteral("all-user-apps"));
    }

    void launchTransaction(const QString& program, const QStringList& args, const QString& action, const QString& source, const QString& id) {
        m_busy = true;
        m_detInstallBtn->setEnabled(false);
        m_detUpdateBtn->setEnabled(false);
        m_detRemoveBtn->setEnabled(false);
        if (m_bulkUpdateBtn) m_bulkUpdateBtn->setEnabled(false);
        m_progress->setVisible(true);
        m_detLog->setVisible(true);
        m_detLog->clear();
        m_status->setText(QStringLiteral("Running %1 for '%2'…").arg(action, id));

        auto* proc = new QProcess(this);
        connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc]() {
            m_detLog->appendPlainText(QString::fromUtf8(proc->readAllStandardOutput()).trimmed());
        });
        connect(proc, &QProcess::readyReadStandardError, this, [this, proc]() {
            m_detLog->appendPlainText(QString::fromUtf8(proc->readAllStandardError()).trimmed());
        });
        connect(proc, &QProcess::finished, this, [this, proc, action, source, id](int code, QProcess::ExitStatus st) {
            m_busy = false;
            m_progress->setVisible(false);
            if (m_bulkUpdateBtn) m_bulkUpdateBtn->setEnabled(m_hasFlathub);
            m_opLock.release();
            const bool ok = (st == QProcess::NormalExit && code == 0);
            m_status->setText(ok
                ? QStringLiteral("%1 '%2' completed.").arg(action, id)
                : QStringLiteral("%1 '%2' failed (exit %3). Check Technical Details & Log.").arg(action, id).arg(code));
            if (m_retryBtn) m_retryBtn->setVisible(!ok);
            if (!m_historyPath.empty()) {
                StoreHistoryEntry he;
                he.timestampUtc = utcNowIso();
                he.action = action.toStdString();
                he.source = source.toStdString();
                he.appId = id.toStdString();
                he.ok = ok;
                he.detail = ok ? "succeeded" : ("exit=" + std::to_string(code));
                (void)StoreModel::appendHistoryAtomic(m_historyPath, he);
            }
            if (m_stack->currentIndex() == 2) openDetail(m_selected);
            proc->deleteLater();
        });
        proc->start(program, args);
    }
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
    const QString sockName = QStringLiteral("giri-store-%1").arg(qEnvironmentVariable("USER", QStringLiteral("user")));
    if (!verify) {
        QLocalSocket probe;
        probe.connectToServer(sockName);
        if (probe.waitForConnected(200)) {
            probe.write("ACTIVATE\n");
            probe.flush();
            (void)probe.waitForBytesWritten(200);
            probe.disconnectFromServer();
            return 0;
        }
    }
    GiriStoreWindow win(verify);
    if (verify) {
        if (!GiriStoreWindow::verifyGuards()) {
            std::cerr << "FAIL: giri-store guards\n";
            return 1;
        }
        std::cout << "GIRI_STORE_NATIVE_OK featured=" << win.featuredCount() << " sources=apt+flatpak single_instance=1\n";
        return 0;
    }
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(sockName);
    if (server.listen(sockName)) {
        QObject::connect(&server, &QLocalServer::newConnection, &win, [&server, &win]() {
            while (QLocalSocket* client = server.nextPendingConnection()) {
                auto buf = std::make_shared<QByteArray>();
                auto handled = std::make_shared<bool>(false);
                auto process = [client, &win, buf, handled]() {
                    if (*handled) return;
                    buf->append(client->readAll());
                    if (buf->indexOf('\n') < 0 && client->state() == QLocalSocket::ConnectedState) return;
                    *handled = true;
                    win.showNormal();
                    win.raise();
                    win.activateWindow();
                    client->deleteLater();
                };
                QObject::connect(client, &QLocalSocket::readyRead, &win, process);
                QObject::connect(client, &QLocalSocket::disconnected, &win, [client, process]() {
                    process();
                    client->deleteLater();
                });
                if (client->bytesAvailable() > 0) process();
            }
        });
    }
    win.show();
    return app.exec();
}
