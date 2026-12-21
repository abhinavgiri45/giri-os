/*
 * Giri OS — Native C++20 / Qt6 File Explorer (giri-files-native)
 *
 * Genuine daily-use file manager backed directly by QFileSystemModel,
 * QStorageInfo, QDesktopServices, QFile::moveToTrash, and FileOpsModel.
 * Zero sample files, zero fake drives, zero silent privilege escalation.
 */

#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/FileOpsModel.hpp"
#include "girishell/PersonalizationConfig.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QInputDialog>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QModelIndexList>
#include <QPushButton>
#include <QSet>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QToolBar>
#include <QTreeView>
#include <QListView>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

using girishell::FileOpsModel;

namespace {

enum class ClipMode { None, Copy, Cut };

QString formatPermissions(QFileDevice::Permissions p) {
    QString s(9, QLatin1Char('-'));
    if (p & QFileDevice::ReadOwner)  s[0] = QLatin1Char('r');
    if (p & QFileDevice::WriteOwner) s[1] = QLatin1Char('w');
    if (p & QFileDevice::ExeOwner)   s[2] = QLatin1Char('x');
    if (p & QFileDevice::ReadGroup)  s[3] = QLatin1Char('r');
    if (p & QFileDevice::WriteGroup) s[4] = QLatin1Char('w');
    if (p & QFileDevice::ExeGroup)   s[5] = QLatin1Char('x');
    if (p & QFileDevice::ReadOther)  s[6] = QLatin1Char('r');
    if (p & QFileDevice::WriteOther) s[7] = QLatin1Char('w');
    if (p & QFileDevice::ExeOther)   s[8] = QLatin1Char('x');
    return s;
}

class GiriFilesWindow final : public QWidget {
public:
    explicit GiriFilesWindow(const QString& startDir, bool previewMode = false, QWidget* parent = nullptr)
        : QWidget(parent)
        , m_previewMode(previewMode) {
        giri::shell::PersonalizationConfig cfg;
        giri::shell::DockModel dock;
        giri::shell::ConfigStore store;
        (void)store.load(cfg, dock);
        m_light = (cfg.appearance().themeMode == giri::shell::ThemeMode::Light);

        setWindowTitle(QStringLiteral("Giri Files"));
        resize(1080, 680);
        setMinimumSize(720, 460);

        m_model = new QFileSystemModel(this);
        m_model->setReadOnly(false);
        connect(m_model, &QFileSystemModel::directoryLoaded, this, [this](const QString& path) {
            m_loadedDirs.insert(QDir::cleanPath(path));
        });
        m_model->setRootPath(QDir::rootPath());
        applyFilters();

        buildUi();
        applyTheme();
        populateSidebar();
        navigateTo(QDir(startDir).exists() ? QDir(startDir).absolutePath() : QDir::homePath(), true);
        (void)m_previewMode;
    }

    void ensurePreviewLoaded(int timeoutMs = 2500) {
        const QString cleanDir = QDir::cleanPath(m_currentDir);
        if (!m_loadedDirs.contains(cleanDir)) {
            QEventLoop loop;
            QTimer timer;
            timer.setSingleShot(true);
            connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
            const auto conn = connect(m_model, &QFileSystemModel::directoryLoaded, &loop, [&](const QString& path) {
                if (QDir::cleanPath(path) == cleanDir) {
                    loop.quit();
                }
            });
            timer.start(timeoutMs);
            loop.exec();
            disconnect(conn);
        }
        m_treeView->setRootIndex(m_model->index(m_currentDir));
        m_treeView->doItemsLayout();
        if (layout()) {
            layout()->activate();
        }
        QApplication::processEvents();
    }

private:
    bool m_previewMode = false;
    bool m_light = false;
    bool m_showHidden = false;
    bool m_gridMode = false;
    ClipMode m_clipMode = ClipMode::None;
    QStringList m_clipPaths;
    QStringList m_history;
    int m_histIdx = -1;
    QString m_currentDir;
    QSet<QString> m_loadedDirs;

    QFileSystemModel* m_model = nullptr;
    QListWidget* m_sidebar = nullptr;
    QLineEdit* m_pathEdit = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QStackedWidget* m_viewStack = nullptr;
    QTreeView* m_treeView = nullptr;
    QListView* m_gridView = nullptr;
    QListWidget* m_searchView = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_fwdBtn = nullptr;
    QPushButton* m_viewToggleBtn = nullptr;
    QPushButton* m_hiddenBtn = nullptr;
    QPushButton* m_pasteBtn = nullptr;

    void applyTheme() {
        const QString bg = m_light ? QStringLiteral("#F1F5F9") : QStringLiteral("#070C1A");
        const QString sideBg = m_light ? QStringLiteral("#E2E8F0") : QStringLiteral("#0B1326");
        const QString panelBg = m_light ? QStringLiteral("#FFFFFF") : QStringLiteral("#0D162B");
        const QString fg = m_light ? QStringLiteral("#0F172A") : QStringLiteral("#E2EEFF");
        const QString border = m_light ? QStringLiteral("#CBD5E1") : QStringLiteral("rgba(56,189,248,70)");
        setStyleSheet(QStringLiteral(
            "QWidget#Root { background: %1; color: %4; }"
            "QListWidget#Sidebar { background: %2; color: %4; border: 1px solid %5; border-radius: 12px; padding: 6px; }"
            "QListWidget#Sidebar::item { padding: 8px 10px; border-radius: 8px; }"
            "QListWidget#Sidebar::item:selected { background: #2563EB; color: #FFFFFF; }"
            "QTreeView, QListView, QListWidget#SearchResults { background: %3; color: %4; border: 1px solid %5; border-radius: 12px; }"
            "QHeaderView::section { background: %2; color: %4; border: none; padding: 6px 8px; font-weight: 600; }"
            "QLineEdit { background: %3; color: %4; border: 1px solid %5; border-radius: 8px; padding: 6px 10px; }"
            "QPushButton { background: %2; color: %4; border: 1px solid %5; border-radius: 8px; padding: 6px 12px; font-weight: 600; }"
            "QPushButton:hover { background: #1D4ED8; color: #FFFFFF; }"
            "QPushButton:disabled { opacity: 0.45; }"
            "QLabel { color: %4; }"
        ).arg(bg, sideBg, panelBg, fg, border));
    }

    void buildUi() {
        setObjectName(QStringLiteral("Root"));
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(14, 12, 14, 10);
        root->setSpacing(10);

        // Top navigation bar
        auto* nav = new QHBoxLayout;
        nav->setSpacing(6);
        m_backBtn = new QPushButton(QStringLiteral("←"));
        m_fwdBtn = new QPushButton(QStringLiteral("→"));
        auto* upBtn = new QPushButton(QStringLiteral("↑"));
        auto* refreshBtn = new QPushButton(QStringLiteral("↻"));
        m_pathEdit = new QLineEdit;
        m_pathEdit->setPlaceholderText(QStringLiteral("Enter folder path..."));
        m_searchEdit = new QLineEdit;
        m_searchEdit->setFixedWidth(210);
        m_searchEdit->setPlaceholderText(QStringLiteral("Search current folder..."));
        m_hiddenBtn = new QPushButton(QStringLiteral("Hidden"));
        m_hiddenBtn->setCheckable(true);
        m_viewToggleBtn = new QPushButton(QStringLiteral("Grid"));
        m_pasteBtn = new QPushButton(QStringLiteral("Paste"));
        m_pasteBtn->setEnabled(false);

        nav->addWidget(m_backBtn);
        nav->addWidget(m_fwdBtn);
        nav->addWidget(upBtn);
        nav->addWidget(refreshBtn);
        nav->addWidget(m_pathEdit, 1);
        nav->addWidget(m_searchEdit);
        nav->addWidget(m_hiddenBtn);
        nav->addWidget(m_viewToggleBtn);
        nav->addWidget(m_pasteBtn);
        root->addLayout(nav);

        // Action row
        auto* actions = new QHBoxLayout;
        actions->setSpacing(6);
        auto* newDirBtn = new QPushButton(QStringLiteral("New Folder"));
        auto* newFileBtn = new QPushButton(QStringLiteral("New File"));
        auto* renameBtn = new QPushButton(QStringLiteral("Rename"));
        auto* copyBtn = new QPushButton(QStringLiteral("Copy"));
        auto* cutBtn = new QPushButton(QStringLiteral("Cut"));
        auto* trashBtn = new QPushButton(QStringLiteral("Delete"));
        auto* propsBtn = new QPushButton(QStringLiteral("Properties"));
        actions->addWidget(newDirBtn);
        actions->addWidget(newFileBtn);
        actions->addWidget(renameBtn);
        actions->addWidget(copyBtn);
        actions->addWidget(cutBtn);
        actions->addWidget(trashBtn);
        actions->addWidget(propsBtn);
        actions->addStretch();
        root->addLayout(actions);

        // Main splitter: sidebar + content stack
        auto* splitter = new QSplitter(Qt::Horizontal);
        m_sidebar = new QListWidget;
        m_sidebar->setObjectName(QStringLiteral("Sidebar"));
        m_sidebar->setMinimumWidth(190);
        m_sidebar->setMaximumWidth(260);
        splitter->addWidget(m_sidebar);

        m_viewStack = new QStackedWidget;
        m_treeView = new QTreeView;
        m_treeView->setModel(m_model);
        m_treeView->setSortingEnabled(true);
        m_treeView->sortByColumn(0, Qt::AscendingOrder);
        m_treeView->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_treeView->setDragEnabled(true);
        m_treeView->setAcceptDrops(true);
        m_treeView->setDropIndicatorShown(true);
        m_treeView->setContextMenuPolicy(Qt::CustomContextMenu);
        m_treeView->header()->setStretchLastSection(true);
        m_treeView->setColumnWidth(0, 320);

        m_gridView = new QListView;
        m_gridView->setModel(m_model);
        m_gridView->setViewMode(QListView::IconMode);
        m_gridView->setResizeMode(QListView::Adjust);
        m_gridView->setGridSize(QSize(116, 92));
        m_gridView->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_gridView->setDragEnabled(true);
        m_gridView->setAcceptDrops(true);
        m_gridView->setContextMenuPolicy(Qt::CustomContextMenu);

        m_searchView = new QListWidget;
        m_searchView->setObjectName(QStringLiteral("SearchResults"));

        m_viewStack->addWidget(m_treeView);
        m_viewStack->addWidget(m_gridView);
        m_viewStack->addWidget(m_searchView);
        splitter->addWidget(m_viewStack);
        splitter->setStretchFactor(1, 1);
        root->addWidget(splitter, 1);

        m_statusLabel = new QLabel;
        root->addWidget(m_statusLabel);

        // Connections
        connect(m_backBtn, &QPushButton::clicked, this, [this] {
            if (m_histIdx > 0) {
                --m_histIdx;
                navigateTo(m_history[m_histIdx], false);
            }
        });
        connect(m_fwdBtn, &QPushButton::clicked, this, [this] {
            if (m_histIdx + 1 < m_history.size()) {
                ++m_histIdx;
                navigateTo(m_history[m_histIdx], false);
            }
        });
        connect(upBtn, &QPushButton::clicked, this, [this] {
            QDir d(m_currentDir);
            if (d.cdUp()) {
                navigateTo(d.absolutePath(), true);
            }
        });
        connect(refreshBtn, &QPushButton::clicked, this, [this] {
            populateSidebar();
            updateStatus();
        });
        connect(m_pathEdit, &QLineEdit::returnPressed, this, [this] {
            const QString target = m_pathEdit->text().trimmed();
            if (QFileInfo(target).isDir()) {
                navigateTo(target, true);
            } else {
                QMessageBox::warning(this, QStringLiteral("Invalid Folder"), QStringLiteral("Folder does not exist: %1").arg(target));
            }
        });
        connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString& q) { runSearch(q); });
        connect(m_hiddenBtn, &QPushButton::toggled, this, [this](bool checked) {
            m_showHidden = checked;
            applyFilters();
            updateStatus();
        });
        connect(m_viewToggleBtn, &QPushButton::clicked, this, [this] {
            m_gridMode = !m_gridMode;
            m_viewToggleBtn->setText(m_gridMode ? QStringLiteral("List") : QStringLiteral("Grid"));
            if (m_searchEdit->text().trimmed().isEmpty()) {
                m_viewStack->setCurrentWidget(m_gridMode ? static_cast<QWidget*>(m_gridView) : static_cast<QWidget*>(m_treeView));
            }
        });
        connect(m_sidebar, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
            const QString path = item->data(Qt::UserRole).toString();
            if (!path.isEmpty()) {
                navigateTo(path, true);
            }
        });
        connect(m_treeView, &QTreeView::activated, this, [this](const QModelIndex& idx) { activateIndex(idx); });
        connect(m_gridView, &QListView::activated, this, [this](const QModelIndex& idx) { activateIndex(idx); });
        connect(m_searchView, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
            const QString path = item->data(Qt::UserRole).toString();
            QFileInfo fi(path);
            if (fi.isDir()) {
                m_searchEdit->clear();
                navigateTo(path, true);
            } else if (fi.exists()) {
                (void)QDesktopServices::openUrl(QUrl::fromLocalFile(path));
            }
        });
        connect(m_treeView, &QTreeView::customContextMenuRequested, this, [this](const QPoint& pos) {
            showContextMenu(m_treeView->viewport()->mapToGlobal(pos));
        });
        connect(m_gridView, &QListView::customContextMenuRequested, this, [this](const QPoint& pos) {
            showContextMenu(m_gridView->viewport()->mapToGlobal(pos));
        });

        connect(newDirBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionNewFolder);
        connect(newFileBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionNewFile);
        connect(renameBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionRename);
        connect(copyBtn, &QPushButton::clicked, this, [this] { actionClipboard(ClipMode::Copy); });
        connect(cutBtn, &QPushButton::clicked, this, [this] { actionClipboard(ClipMode::Cut); });
        connect(m_pasteBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionPaste);
        connect(trashBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionDelete);
        connect(propsBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionProperties);
    }

    void addPlace(const QString& label, const QString& path) {
        if (path.isEmpty() || !QFileInfo(path).isDir()) {
            return;
        }
        auto* item = new QListWidgetItem(label, m_sidebar);
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
    }

    void populateSidebar() {
        m_sidebar->clear();
        addPlace(QStringLiteral("Home"), QDir::homePath());
        addPlace(QStringLiteral("Desktop"), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
        addPlace(QStringLiteral("Documents"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
        addPlace(QStringLiteral("Downloads"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
        addPlace(QStringLiteral("Pictures"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
        addPlace(QStringLiteral("Music"), QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
        addPlace(QStringLiteral("Videos"), QStandardPaths::writableLocation(QStandardPaths::MoviesLocation));
        addPlace(QStringLiteral("Root (/)"), QDir::rootPath());

        // Real mounted filesystems via QStorageInfo (never fabricated drives)
        for (const QStorageInfo& vol : QStorageInfo::mountedVolumes()) {
            if (!vol.isValid() || !vol.isReady()) {
                continue;
            }
            const QString rootP = vol.rootPath();
            if (rootP == QStringLiteral("/") ||
                rootP.startsWith(QStringLiteral("/proc")) ||
                rootP.startsWith(QStringLiteral("/sys")) ||
                rootP.startsWith(QStringLiteral("/dev")) ||
                rootP.startsWith(QStringLiteral("/run/user")) ||
                rootP.startsWith(QStringLiteral("/__")) ||
                rootP.startsWith(QStringLiteral("/github/"))) {
                continue;
            }
            const QString volName = vol.displayName().isEmpty() ? rootP : vol.displayName();
            addPlace(volName + QStringLiteral(" (") + QString::fromStdString(FileOpsModel::humanReadableSize(static_cast<std::uint64_t>(std::max<qint64>(0, vol.bytesAvailable())))) + QStringLiteral(" free)"), rootP);
        }
    }

    void applyFilters() {
        QDir::Filters f = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::AllDirs;
        if (m_showHidden) {
            f |= QDir::Hidden;
        }
        m_model->setFilter(f);
    }

    void navigateTo(const QString& dirPath, bool pushHistory) {
        QFileInfo fi(dirPath);
        if (!fi.isDir() || !fi.isReadable()) {
            QMessageBox::warning(this, QStringLiteral("Cannot Open Folder"), QStringLiteral("Permission denied or missing folder:\n%1").arg(dirPath));
            return;
        }
        m_currentDir = QDir(dirPath).absolutePath();
        const QModelIndex idx = m_model->setRootPath(m_currentDir);
        m_treeView->setRootIndex(idx);
        m_gridView->setRootIndex(idx);
        m_pathEdit->setText(m_currentDir);

        if (pushHistory) {
            while (m_history.size() > m_histIdx + 1) {
                m_history.removeLast();
            }
            if (m_history.isEmpty() || m_history.last() != m_currentDir) {
                m_history.append(m_currentDir);
                m_histIdx = m_history.size() - 1;
            }
        }
        m_backBtn->setEnabled(m_histIdx > 0);
        m_fwdBtn->setEnabled(m_histIdx + 1 < m_history.size());
        updateStatus();
    }

    void updateStatus() {
        QDir d(m_currentDir);
        QDir::Filters f = QDir::AllEntries | QDir::NoDotAndDotDot;
        if (m_showHidden) f |= QDir::Hidden;
        const int count = d.entryList(f).size();
        QStorageInfo storage(m_currentDir);
        QString freeTxt = QStringLiteral("Unknown");
        if (storage.isValid() && storage.isReady()) {
            freeTxt = QString::fromStdString(FileOpsModel::humanReadableSize(static_cast<std::uint64_t>(std::max<qint64>(0, storage.bytesAvailable()))));
        }
        m_statusLabel->setText(QStringLiteral("%1 item(s)  •  Free space: %2  •  %3")
            .arg(count).arg(freeTxt, m_currentDir));
    }

    void activateIndex(const QModelIndex& idx) {
        if (!idx.isValid()) return;
        const QString path = m_model->filePath(idx);
        if (QFileInfo(path).isDir()) {
            navigateTo(path, true);
        } else {
            (void)QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        }
    }

    QStringList selectedPaths() const {
        QAbstractItemView* active = m_gridMode ? static_cast<QAbstractItemView*>(m_gridView) : static_cast<QAbstractItemView*>(m_treeView);
        QStringList out;
        for (const QModelIndex& idx : active->selectionModel()->selectedRows(0)) {
            out.append(m_model->filePath(idx));
        }
        if (out.isEmpty()) {
            for (const QModelIndex& idx : active->selectionModel()->selectedIndexes()) {
                if (idx.column() == 0) {
                    const QString p = m_model->filePath(idx);
                    if (!out.contains(p)) out.append(p);
                }
            }
        }
        return out;
    }

    void runSearch(const QString& q) {
        const QString trimmed = q.trimmed();
        if (trimmed.isEmpty()) {
            m_viewStack->setCurrentWidget(m_gridMode ? static_cast<QWidget*>(m_gridView) : static_cast<QWidget*>(m_treeView));
            return;
        }
        m_searchView->clear();
        const auto hits = FileOpsModel::search(m_currentDir.toStdString(), trimmed.toStdString(), m_showHidden, 200);
        for (const auto& h : hits) {
            const QString tag = h.isDirectory ? QStringLiteral("[Folder] ") : QStringLiteral("[File] ");
            auto* item = new QListWidgetItem(
                tag + QString::fromStdString(h.name) + QStringLiteral("  —  ") + QString::fromStdString(h.path),
                m_searchView);
            item->setData(Qt::UserRole, QString::fromStdString(h.path));
        }
        m_viewStack->setCurrentWidget(m_searchView);
        m_statusLabel->setText(QStringLiteral("%1 search result(s) for '%2'").arg(hits.size()).arg(trimmed));
    }

    void showContextMenu(const QPoint& globalPos) {
        QMenu menu(this);
        menu.addAction(QStringLiteral("New Folder"), this, &GiriFilesWindow::actionNewFolder);
        menu.addAction(QStringLiteral("New File"), this, &GiriFilesWindow::actionNewFile);
        menu.addSeparator();
        menu.addAction(QStringLiteral("Rename"), this, &GiriFilesWindow::actionRename);
        menu.addAction(QStringLiteral("Copy"), this, [this] { actionClipboard(ClipMode::Copy); });
        menu.addAction(QStringLiteral("Cut"), this, [this] { actionClipboard(ClipMode::Cut); });
        QAction* pasteAct = menu.addAction(QStringLiteral("Paste"), this, &GiriFilesWindow::actionPaste);
        pasteAct->setEnabled(!m_clipPaths.isEmpty());
        menu.addSeparator();
        menu.addAction(QStringLiteral("Move to Trash / Delete"), this, &GiriFilesWindow::actionDelete);
        menu.addAction(QStringLiteral("Properties"), this, &GiriFilesWindow::actionProperties);
        menu.exec(globalPos);
    }

    void actionNewFolder() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("New Folder"), QStringLiteral("Folder name:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        const auto res = FileOpsModel::createDirectory(m_currentDir.toStdString(), name.toStdString());
        if (!res.ok) {
            QMessageBox::warning(this, QStringLiteral("New Folder Failed"), QString::fromStdString(res.error));
        }
        updateStatus();
    }

    void actionNewFile() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("New File"), QStringLiteral("File name:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        const auto res = FileOpsModel::createEmptyFile(m_currentDir.toStdString(), name.toStdString());
        if (!res.ok) {
            QMessageBox::warning(this, QStringLiteral("New File Failed"), QString::fromStdString(res.error));
        }
        updateStatus();
    }

    void actionRename() {
        const QStringList sel = selectedPaths();
        if (sel.size() != 1) return;
        QFileInfo fi(sel.first());
        bool ok = false;
        const QString newName = QInputDialog::getText(this, QStringLiteral("Rename"), QStringLiteral("New name:"), QLineEdit::Normal, fi.fileName(), &ok).trimmed();
        if (!ok || newName.isEmpty()) return;
        const auto res = FileOpsModel::renameEntry(sel.first().toStdString(), newName.toStdString());
        if (!res.ok) {
            QMessageBox::warning(this, QStringLiteral("Rename Failed"), QString::fromStdString(res.error));
        }
    }

    void actionClipboard(ClipMode mode) {
        const QStringList sel = selectedPaths();
        if (sel.isEmpty()) return;
        m_clipMode = mode;
        m_clipPaths = sel;
        m_pasteBtn->setEnabled(true);
        m_statusLabel->setText(QStringLiteral("%1 %2 item(s) ready to paste")
            .arg(mode == ClipMode::Copy ? QStringLiteral("Copied") : QStringLiteral("Cut"))
            .arg(sel.size()));
    }

    void actionPaste() {
        if (m_clipPaths.isEmpty() || m_clipMode == ClipMode::None) return;
        for (const QString& src : m_clipPaths) {
            const auto res = (m_clipMode == ClipMode::Copy)
                ? FileOpsModel::copyEntry(src.toStdString(), m_currentDir.toStdString())
                : FileOpsModel::moveEntry(src.toStdString(), m_currentDir.toStdString());
            if (!res.ok) {
                QMessageBox::warning(this, QStringLiteral("Paste Failed"), QString::fromStdString(res.error));
                break;
            }
        }
        if (m_clipMode == ClipMode::Cut) {
            m_clipPaths.clear();
            m_clipMode = ClipMode::None;
            m_pasteBtn->setEnabled(false);
        }
        updateStatus();
    }

    void actionDelete() {
        const QStringList sel = selectedPaths();
        if (sel.isEmpty()) return;
        const auto reply = QMessageBox::question(
            this,
            QStringLiteral("Delete Items"),
            QStringLiteral("Move %1 selected item(s) to Trash (or permanently delete if Trash is unavailable)?").arg(sel.size()),
            QMessageBox::Yes | QMessageBox::No);
        if (reply != QMessageBox::Yes) return;
        for (const QString& path : sel) {
            if (!QFile::moveToTrash(path)) {
                const auto res = FileOpsModel::removeEntryRecursive(path.toStdString());
                if (!res.ok) {
                    QMessageBox::warning(this, QStringLiteral("Delete Failed"), QString::fromStdString(res.error));
                    break;
                }
            }
        }
        updateStatus();
    }

    void actionProperties() {
        const QStringList sel = selectedPaths();
        const QString target = sel.isEmpty() ? m_currentDir : sel.first();
        QFileInfo fi(target);
        const QString msg = QStringLiteral(
            "Name: %1\nPath: %2\nType: %3\nSize: %4\nModified: %5\nPermissions: %6\nOwner: %7")
            .arg(fi.fileName().isEmpty() ? fi.absoluteFilePath() : fi.fileName(),
                 fi.absoluteFilePath(),
                 fi.isDir() ? QStringLiteral("Folder") : QStringLiteral("File"),
                 QString::fromStdString(FileOpsModel::humanReadableSize(static_cast<std::uint64_t>(std::max<qint64>(0, fi.size())))),
                 fi.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                 formatPermissions(fi.permissions()),
                 fi.owner());
        QMessageBox::information(this, QStringLiteral("Properties"), msg);
    }
};

} // namespace

int main(int argc, char** argv) {
    bool verify = false;
    QString startDir = QDir::homePath();
    std::string previewOut;
    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--verify") verify = true;
        else if (arg == "--dir" && i + 1 < argc) startDir = QString::fromLocal8Bit(argv[++i]);
        else if (arg == "--preview-frame" && i + 1 < argc) previewOut = argv[++i];
    }

    if (verify) {
        const bool ok = FileOpsModel::isSafeEntryName("notes.txt") &&
                        !FileOpsModel::isSafeEntryName("../escape") &&
                        FileOpsModel::humanReadableSize(2048) == "2.00 KiB";
        if (!ok) {
            std::cerr << "GIRI_FILES_NATIVE_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_FILES_NATIVE_OK\n";
        return 0;
    }

    QApplication app(argc, argv);
    GiriFilesWindow win(startDir, !previewOut.empty());
    if (!previewOut.empty()) {
        win.ensurePreviewLoaded();
        QImage img(win.size(), QImage::Format_ARGB32_Premultiplied);
        win.render(&img);
        if (!img.save(QString::fromStdString(previewOut))) {
            return 1;
        }
        std::cout << "GIRI_FILES_NATIVE_PREVIEW_OK " << previewOut << "\n";
        return 0;
    }
    win.show();
    return app.exec();
}
