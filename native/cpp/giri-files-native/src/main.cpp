/*
 * Giri OS — Native C++20 / Qt6 File Manager (giri-files-native)
 *
 * Production native file manager backed directly by QFileSystemModel,
 * QStorageInfo, QDesktopServices, QFile::moveToTrash, ConfigStore,
 * and FileOpsModel. Includes:
 * - Crisp bundled/vector Giri OS file & folder icons (no blank boxes without icon theme)
 * - Places sidebar: Home, Recent, Starred, XDG folders, Root (/), real mounted volumes
 * - Clickable breadcrumb navigation bar with toggle-to-edit path field
 * - Single clean toolbar + collapsible read-only Preview Panel (image, text, PDF, fallback)
 * - List & Grid views with empty/search/error states and Starred/Recent persistence
 * - Zero fake drives, zero sample files, zero file mutation during preview.
 */

#include "giriglass/GiriBranding.hpp"
#include "giriglass/GlassThemeManager.hpp"
#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/FileOpsModel.hpp"
#include "girishell/PersonalizationConfig.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEventLoop>
#include <QFile>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QModelIndexList>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPolygonF>
#include <QProcess>
#include <QPushButton>
#include <QRect>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using girishell::FileOpsModel;

namespace {

constexpr qint64 kMaxTextPreviewBytes = 65536;       // 64 KiB safe read-only text preview
constexpr qint64 kMaxImagePreviewBytes = 24 * 1024 * 1024;  // 24 MiB safety guard

enum class ClipMode { None, Copy, Cut };
enum class VirtualPlace { None, Recent, Starred, Trash };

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

QString classifyExtension(const QString& suffixLower) {
    if (suffixLower == QStringLiteral("png") || suffixLower == QStringLiteral("jpg") ||
        suffixLower == QStringLiteral("jpeg") || suffixLower == QStringLiteral("webp") ||
        suffixLower == QStringLiteral("gif") || suffixLower == QStringLiteral("bmp") ||
        suffixLower == QStringLiteral("svg")) {
        return QStringLiteral("image");
    }
    if (suffixLower == QStringLiteral("pdf")) {
        return QStringLiteral("pdf");
    }
    if (suffixLower == QStringLiteral("txt") || suffixLower == QStringLiteral("md") ||
        suffixLower == QStringLiteral("json") || suffixLower == QStringLiteral("yaml") ||
        suffixLower == QStringLiteral("yml") || suffixLower == QStringLiteral("toml") ||
        suffixLower == QStringLiteral("ini") || suffixLower == QStringLiteral("conf") ||
        suffixLower == QStringLiteral("cfg") || suffixLower == QStringLiteral("log") ||
        suffixLower == QStringLiteral("csv") || suffixLower == QStringLiteral("xml") ||
        suffixLower == QStringLiteral("html") || suffixLower == QStringLiteral("css") ||
        suffixLower == QStringLiteral("sh") || suffixLower == QStringLiteral("py") ||
        suffixLower == QStringLiteral("c") || suffixLower == QStringLiteral("h") ||
        suffixLower == QStringLiteral("cpp") || suffixLower == QStringLiteral("hpp") ||
        suffixLower == QStringLiteral("rs") || suffixLower == QStringLiteral("js") ||
        suffixLower == QStringLiteral("ts") || suffixLower == QStringLiteral("cmake") ||
        suffixLower == QStringLiteral("desktop") || suffixLower == QStringLiteral("service")) {
        return QStringLiteral("text");
    }
    if (suffixLower == QStringLiteral("zip") || suffixLower == QStringLiteral("tar") ||
        suffixLower == QStringLiteral("gz") || suffixLower == QStringLiteral("xz") ||
        suffixLower == QStringLiteral("bz2") || suffixLower == QStringLiteral("7z") ||
        suffixLower == QStringLiteral("zst") || suffixLower == QStringLiteral("deb")) {
        return QStringLiteral("archive");
    }
    if (suffixLower == QStringLiteral("mp3") || suffixLower == QStringLiteral("wav") ||
        suffixLower == QStringLiteral("flac") || suffixLower == QStringLiteral("ogg") ||
        suffixLower == QStringLiteral("m4a")) {
        return QStringLiteral("audio");
    }
    if (suffixLower == QStringLiteral("mp4") || suffixLower == QStringLiteral("mkv") ||
        suffixLower == QStringLiteral("webm") || suffixLower == QStringLiteral("avi") ||
        suffixLower == QStringLiteral("mov")) {
        return QStringLiteral("video");
    }
    return QStringLiteral("other");
}

QString friendlyTypeLabel(const QFileInfo& fi) {
    if (fi.isDir()) {
        return QStringLiteral("Folder");
    }
    if (fi.isSymLink()) {
        return QStringLiteral("Symbolic Link");
    }
    const QString ext = fi.suffix().toLower();
    if (ext.isEmpty()) {
        return QStringLiteral("File");
    }
    const QString kind = classifyExtension(ext);
    if (kind == QStringLiteral("image")) return ext.toUpper() + QStringLiteral(" Image");
    if (kind == QStringLiteral("pdf")) return QStringLiteral("PDF Document");
    if (kind == QStringLiteral("archive")) return ext.toUpper() + QStringLiteral(" Archive");
    if (kind == QStringLiteral("audio")) return ext.toUpper() + QStringLiteral(" Audio");
    if (kind == QStringLiteral("video")) return ext.toUpper() + QStringLiteral(" Video");
    if (ext == QStringLiteral("md")) return QStringLiteral("Markdown");
    if (ext == QStringLiteral("cpp") || ext == QStringLiteral("hpp") || ext == QStringLiteral("c") || ext == QStringLiteral("h")) {
        return ext.toUpper() + QStringLiteral(" Source");
    }
    if (ext == QStringLiteral("py")) return QStringLiteral("Python Script");
    if (ext == QStringLiteral("sh")) return QStringLiteral("Shell Script");
    if (ext == QStringLiteral("json")) return QStringLiteral("JSON Data");
    if (ext == QStringLiteral("txt")) return QStringLiteral("Plain Text");
    return ext.toUpper() + QStringLiteral(" File");
}

bool looksBinary(const QByteArray& sample) {
    if (sample.isEmpty()) {
        return false;
    }
    const int n = std::min(sample.size(), static_cast<qsizetype>(2048));
    int ctrlCount = 0;
    for (int i = 0; i < n; ++i) {
        const auto b = static_cast<unsigned char>(sample.at(i));
        if (b == 0) {
            return true;
        }
        if (b < 0x09 || (b > 0x0D && b < 0x20)) {
            ++ctrlCount;
        }
    }
    return (ctrlCount * 10 > n);
}

QIcon renderGlyphIcon(const QString& kind, int px = 32, bool light = false) {
    const int s = px * 2;
    QPixmap pm(s, s);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QColor cyan(56, 189, 248);
    const QColor blue(37, 99, 235);
    const QColor slate = light ? QColor(71, 85, 105) : QColor(148, 163, 184);
    const QColor fg = light ? QColor(30, 41, 59) : QColor(226, 238, 255);

    if (kind == QStringLiteral("folder")) {
        p.setPen(QPen(cyan.darker(115), 2.0));
        p.setBrush(QColor(22, 62, 128, 235));
        QPolygonF tab;
        tab << QPointF(s * 0.10, s * 0.24) << QPointF(s * 0.40, s * 0.24)
            << QPointF(s * 0.48, s * 0.34) << QPointF(s * 0.90, s * 0.34)
            << QPointF(s * 0.90, s * 0.80) << QPointF(s * 0.10, s * 0.80);
        p.drawPolygon(tab);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(56, 189, 248, 95));
        p.drawRoundedRect(QRectF(s * 0.12, s * 0.42, s * 0.76, s * 0.35), 4, 4);
    } else if (kind == QStringLiteral("home") || kind == QStringLiteral("drive") ||
               kind == QStringLiteral("star") || kind == QStringLiteral("recent") ||
               kind == QStringLiteral("trash") || kind == QStringLiteral("trash-full") ||
               kind == QStringLiteral("desktop") || kind == QStringLiteral("docs") ||
               kind == QStringLiteral("downloads") || kind == QStringLiteral("pictures") ||
               kind == QStringLiteral("music") || kind == QStringLiteral("videos")) {
        p.setBrush(Qt::NoBrush);
        if (kind == QStringLiteral("trash") || kind == QStringLiteral("trash-full")) {
            const bool full = (kind == QStringLiteral("trash-full"));
            p.setPen(QPen(full ? QColor(248, 113, 113) : slate, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(full ? QColor(248, 113, 113, 60) : Qt::NoBrush);
            p.drawLine(QPointF(s * 0.20, s * 0.26), QPointF(s * 0.80, s * 0.26));
            p.drawLine(QPointF(s * 0.38, s * 0.16), QPointF(s * 0.62, s * 0.16));
            p.drawRoundedRect(QRectF(s * 0.26, s * 0.26, s * 0.48, s * 0.58), 5, 5);
            p.drawLine(QPointF(s * 0.42, s * 0.40), QPointF(s * 0.42, s * 0.72));
            p.drawLine(QPointF(s * 0.58, s * 0.40), QPointF(s * 0.58, s * 0.72));
        } else if (kind == QStringLiteral("star")) {
            p.setPen(QPen(QColor(251, 191, 36), 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(QColor(251, 191, 36, 180));
            QPolygonF st;
            st << QPointF(s * 0.50, s * 0.14) << QPointF(s * 0.61, s * 0.38)
               << QPointF(s * 0.87, s * 0.41) << QPointF(s * 0.68, s * 0.59)
               << QPointF(s * 0.73, s * 0.85) << QPointF(s * 0.50, s * 0.72)
               << QPointF(s * 0.27, s * 0.85) << QPointF(s * 0.32, s * 0.59)
               << QPointF(s * 0.13, s * 0.41) << QPointF(s * 0.39, s * 0.38);
            p.drawPolygon(st);
        } else if (kind == QStringLiteral("recent")) {
            p.setPen(QPen(cyan, 3.0, Qt::SolidLine, Qt::RoundCap));
            p.drawEllipse(QRectF(s * 0.16, s * 0.16, s * 0.68, s * 0.68));
            p.drawLine(QPointF(s * 0.50, s * 0.30), QPointF(s * 0.50, s * 0.52));
            p.drawLine(QPointF(s * 0.50, s * 0.52), QPointF(s * 0.66, s * 0.60));
        } else if (kind == QStringLiteral("home")) {
            p.setPen(QPen(cyan, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(QPointF(s * 0.14, s * 0.48), QPointF(s * 0.50, s * 0.16));
            p.drawLine(QPointF(s * 0.50, s * 0.16), QPointF(s * 0.86, s * 0.48));
            p.drawRoundedRect(QRectF(s * 0.24, s * 0.46, s * 0.52, s * 0.38), 3, 3);
        } else if (kind == QStringLiteral("drive")) {
            p.setPen(QPen(slate, 2.8));
            p.setBrush(QColor(24, 38, 66));
            p.drawRoundedRect(QRectF(s * 0.14, s * 0.28, s * 0.72, s * 0.44), 6, 6);
            p.setPen(Qt::NoPen);
            p.setBrush(cyan);
            p.drawEllipse(QPointF(s * 0.72, s * 0.50), 3.2, 3.2);
        } else if (kind == QStringLiteral("downloads")) {
            p.setPen(QPen(cyan, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(QPointF(s * 0.50, s * 0.18), QPointF(s * 0.50, s * 0.62));
            p.drawLine(QPointF(s * 0.32, s * 0.46), QPointF(s * 0.50, s * 0.64));
            p.drawLine(QPointF(s * 0.68, s * 0.46), QPointF(s * 0.50, s * 0.64));
            p.drawLine(QPointF(s * 0.18, s * 0.78), QPointF(s * 0.82, s * 0.78));
        } else if (kind == QStringLiteral("pictures")) {
            p.setPen(QPen(QColor(167, 139, 250), 2.8));
            p.drawRoundedRect(QRectF(s * 0.14, s * 0.20, s * 0.72, s * 0.60), 6, 6);
            p.drawLine(QPointF(s * 0.20, s * 0.70), QPointF(s * 0.42, s * 0.46));
            p.drawLine(QPointF(s * 0.42, s * 0.46), QPointF(s * 0.62, s * 0.64));
            p.drawLine(QPointF(s * 0.62, s * 0.64), QPointF(s * 0.78, s * 0.50));
            p.setBrush(cyan);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(s * 0.66, s * 0.36), 4.0, 4.0);
        } else if (kind == QStringLiteral("music")) {
            p.setPen(QPen(QColor(244, 114, 182), 3.0, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(s * 0.42, s * 0.70), QPointF(s * 0.42, s * 0.22));
            p.drawLine(QPointF(s * 0.42, s * 0.22), QPointF(s * 0.76, s * 0.16));
            p.drawLine(QPointF(s * 0.76, s * 0.16), QPointF(s * 0.76, s * 0.62));
            p.setBrush(QColor(244, 114, 182));
            p.drawEllipse(QPointF(s * 0.32, s * 0.72), 6.0, 5.0);
            p.drawEllipse(QPointF(s * 0.66, s * 0.64), 6.0, 5.0);
        } else if (kind == QStringLiteral("videos")) {
            p.setPen(QPen(QColor(251, 146, 60), 2.8));
            p.drawRoundedRect(QRectF(s * 0.14, s * 0.22, s * 0.72, s * 0.56), 6, 6);
            p.setBrush(QColor(251, 146, 60));
            p.setPen(Qt::NoPen);
            QPolygonF play;
            play << QPointF(s * 0.42, s * 0.36) << QPointF(s * 0.66, s * 0.50) << QPointF(s * 0.42, s * 0.64);
            p.drawPolygon(play);
        } else {
            p.setPen(QPen(fg, 2.6));
            p.drawRoundedRect(QRectF(s * 0.18, s * 0.16, s * 0.64, s * 0.68), 5, 5);
            p.drawLine(QPointF(s * 0.30, s * 0.36), QPointF(s * 0.70, s * 0.36));
            p.drawLine(QPointF(s * 0.30, s * 0.52), QPointF(s * 0.70, s * 0.52));
            p.drawLine(QPointF(s * 0.30, s * 0.68), QPointF(s * 0.56, s * 0.68));
        }
    } else {
        // Document card with subtle colored accent stripe by file class
        QColor accent = slate;
        if (kind == QStringLiteral("image")) accent = QColor(167, 139, 250);
        else if (kind == QStringLiteral("text")) accent = cyan;
        else if (kind == QStringLiteral("pdf")) accent = QColor(248, 113, 113);
        else if (kind == QStringLiteral("archive")) accent = QColor(45, 212, 191);
        else if (kind == QStringLiteral("audio")) accent = QColor(244, 114, 182);
        else if (kind == QStringLiteral("video")) accent = QColor(251, 146, 60);
        else accent = blue.lighter(130);

        p.setPen(QPen(accent, 2.2));
        p.setBrush(QColor(18, 28, 52, 235));
        p.drawRoundedRect(QRectF(s * 0.20, s * 0.12, s * 0.60, s * 0.76), 6, 6);

        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawRoundedRect(QRectF(s * 0.28, s * 0.24, s * 0.44, s * 0.10), 2.5, 2.5);
        p.setBrush(QColor(148, 175, 215, 165));
        p.drawRoundedRect(QRectF(s * 0.28, s * 0.44, s * 0.44, s * 0.06), 2, 2);
        p.drawRoundedRect(QRectF(s * 0.28, s * 0.58, s * 0.34, s * 0.06), 2, 2);
        p.drawRoundedRect(QRectF(s * 0.28, s * 0.72, s * 0.26, s * 0.06), 2, 2);
    }
    pm.setDevicePixelRatio(2.0);
    return QIcon(pm);
}

class GiriFileIconProvider final : public QFileIconProvider {
public:
    QIcon icon(IconType type) const override {
        if (type == Folder) return m_folder;
        return m_other;
    }

    QIcon icon(const QFileInfo& info) const override {
        if (info.isDir()) return m_folder;
        const QString kind = classifyExtension(info.suffix().toLower());
        if (kind == QStringLiteral("image")) return m_image;
        if (kind == QStringLiteral("text")) return m_text;
        if (kind == QStringLiteral("pdf")) return m_pdf;
        if (kind == QStringLiteral("archive")) return m_archive;
        if (kind == QStringLiteral("audio")) return m_audio;
        if (kind == QStringLiteral("video")) return m_video;
        return m_other;
    }

private:
    QIcon m_folder{renderGlyphIcon(QStringLiteral("folder"), 32)};
    QIcon m_image{renderGlyphIcon(QStringLiteral("image"), 32)};
    QIcon m_text{renderGlyphIcon(QStringLiteral("text"), 32)};
    QIcon m_pdf{renderGlyphIcon(QStringLiteral("pdf"), 32)};
    QIcon m_archive{renderGlyphIcon(QStringLiteral("archive"), 32)};
    QIcon m_audio{renderGlyphIcon(QStringLiteral("audio"), 32)};
    QIcon m_video{renderGlyphIcon(QStringLiteral("video"), 32)};
    QIcon m_other{renderGlyphIcon(QStringLiteral("other"), 32)};
};

QString filesStatePath() {
    QString cfgDir;
    const QString xdg = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (!xdg.isEmpty()) {
        cfgDir = xdg + QStringLiteral("/giri");
    } else {
        cfgDir = QDir::homePath() + QStringLiteral("/.config/giri");
    }
    return cfgDir + QStringLiteral("/files-state.json");
}

void loadFilesState(QStringList& outStarred, QStringList& outRecent, const QString& pathOverride = {}) {
    outStarred.clear();
    outRecent.clear();
    QFile f(pathOverride.isEmpty() ? filesStatePath() : pathOverride);
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) {
        return;
    }
    const QJsonObject obj = doc.object();
    for (const QJsonValue& v : obj.value(QStringLiteral("starred")).toArray()) {
        const QString s = v.toString();
        if (!s.isEmpty() && !outStarred.contains(s)) outStarred.push_back(s);
    }
    for (const QJsonValue& v : obj.value(QStringLiteral("recent")).toArray()) {
        const QString s = v.toString();
        if (!s.isEmpty() && !outRecent.contains(s)) outRecent.push_back(s);
    }
}

bool saveFilesState(const QStringList& starred, const QStringList& recent, const QString& pathOverride = {}) {
    QJsonObject obj;
    obj.insert(QStringLiteral("schema_version"), 1);
    QJsonArray sa;
    for (const QString& s : starred) sa.push_back(s);
    QJsonArray ra;
    for (const QString& r : recent) ra.push_back(r);
    obj.insert(QStringLiteral("starred"), sa);
    obj.insert(QStringLiteral("recent"), ra);
    const QByteArray data = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    const QString target = pathOverride.isEmpty() ? filesStatePath() : pathOverride;
    return giri::shell::ConfigStore::atomicWriteFile(target.toStdString(), data.toStdString());
}

class GiriTrashSidebar final : public QListWidget {
public:
    explicit GiriTrashSidebar(QWidget* parent = nullptr) : QListWidget(parent) {
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
        setDropIndicatorShown(true);
    }
    std::function<void(const QStringList&)> onDropToTrash;
    std::function<void(const QString&, const QStringList&)> onDropToFolder;

protected:
    void dragEnterEvent(QDragEnterEvent* ev) override {
        if (ev->mimeData() && ev->mimeData()->hasUrls()) {
            ev->acceptProposedAction();
            return;
        }
        QListWidget::dragEnterEvent(ev);
    }
    void dragMoveEvent(QDragMoveEvent* ev) override {
        if (ev->mimeData() && ev->mimeData()->hasUrls()) {
            QListWidgetItem* item = itemAt(ev->position().toPoint());
            if (item && (item->data(Qt::UserRole + 1).toString() == QStringLiteral("trash") ||
                         !item->data(Qt::UserRole).toString().isEmpty())) {
                ev->acceptProposedAction();
                return;
            }
        }
        ev->ignore();
    }
    void dropEvent(QDropEvent* ev) override {
        if (!ev->mimeData() || !ev->mimeData()->hasUrls()) {
            ev->ignore();
            return;
        }
        QListWidgetItem* item = itemAt(ev->position().toPoint());
        if (!item) {
            ev->ignore();
            return;
        }
        QStringList paths;
        for (const QUrl& u : ev->mimeData()->urls()) {
            if (u.isLocalFile()) {
                paths.append(u.toLocalFile());
            }
        }
        if (paths.isEmpty()) {
            ev->ignore();
            return;
        }
        if (item->data(Qt::UserRole + 1).toString() == QStringLiteral("trash") && onDropToTrash) {
            onDropToTrash(paths);
            ev->acceptProposedAction();
            return;
        }
        const QString destDir = item->data(Qt::UserRole).toString();
        if (!destDir.isEmpty() && QFileInfo(destDir).isDir() && onDropToFolder) {
            onDropToFolder(destDir, paths);
            ev->acceptProposedAction();
            return;
        }
        ev->ignore();
    }
};

class GiriFileSystemModel final : public QFileSystemModel {
public:
    explicit GiriFileSystemModel(const GiriFileIconProvider& provider, QObject* parent = nullptr)
        : QFileSystemModel(parent)
        , m_provider(provider) {
        setOption(QFileSystemModel::DontUseCustomDirectoryIcons, true);
    }

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override {
        if (role == Qt::DecorationRole && index.column() == 0 && index.isValid()) {
            return m_provider.icon(fileInfo(index));
        }
        if (role == Qt::DisplayRole && index.column() == 1 && index.isValid()) {
            const QFileInfo fi = fileInfo(index);
            if (fi.isSymLink() && !fi.exists()) {
                return QStringLiteral("Broken");
            }
        }
        return QFileSystemModel::data(index, role);
    }

private:
    const GiriFileIconProvider& m_provider;
};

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
        const bool solidStyle = (cfg.appearance().surfaceStyle == giri::shell::SurfaceStyle::Solid);
        if (!previewMode) {
            auto& mgr = giri::glass::GlassThemeManager::instance();
            m_useArgbGlass = !solidStyle && mgr.compositorActive() && mgr.x11ScreenHasDepth32();
            m_glassAlpha = m_useArgbGlass
                ? std::clamp(148 + (cfg.appearance().transparencyIntensity * 68) / 100, 158, 224)
                : 255;
            if (m_useArgbGlass) {
                setAttribute(Qt::WA_TranslucentBackground, true);
                setAutoFillBackground(false);
            }
        }
        loadFilesState(m_starred, m_recent);

        setWindowTitle(QStringLiteral("Giri Files"));
        setWindowIcon(renderGlyphIcon(QStringLiteral("folder"), 32));
        if (const QScreen* scr = QGuiApplication::primaryScreen()) {
            const QRect avail = scr->availableGeometry();
            resize(std::min(1180, std::max(640, avail.width() - 40)),
                   std::min(640, std::max(480, avail.height() - 32)));
        } else {
            resize(1160, 640);
        }
        setMinimumSize(620, 420);

        m_model = new GiriFileSystemModel(m_iconProvider, this);
        m_model->setReadOnly(false);
        connect(m_model, &QFileSystemModel::directoryLoaded, this, [this](const QString& path) {
            m_loadedDirs.insert(QDir::cleanPath(path));
            if (m_viewStack && m_searchEdit && m_statusLabel &&
                QDir::cleanPath(path) == QDir::cleanPath(m_currentDir) &&
                m_virtualPlace == VirtualPlace::None) {
                refreshEmptyState();
                updateStatus();
            }
        });
        applyFilters();

        buildUi();
        applyTheme();
        populateSidebar();
        setupShortcuts();
        m_model->setRootPath(QDir::rootPath());
        navigateTo(QDir(startDir).exists() ? QDir(startDir).absolutePath() : QDir::homePath(), true);
        (void)m_previewMode;
    }

    ~GiriFilesWindow() override {
        delete m_model;
        m_model = nullptr;
    }

    void setGridMode(bool grid) {
        m_gridMode = grid;
        m_viewToggleBtn->setText(m_gridMode ? QStringLiteral("List") : QStringLiteral("Grid"));
        if (m_virtualPlace == VirtualPlace::None && m_searchEdit->text().trimmed().isEmpty()) {
            refreshEmptyState();
        }
    }

    void openTrashView() {
        showVirtualPlace(VirtualPlace::Trash);
    }

    void setPreviewPanelVisible(bool visible) {
        m_previewPane->setVisible(visible);
        m_previewToggleBtn->setChecked(visible);
    }

    void selectAndPreviewPath(const QString& path) {
        QFileInfo fi(path);
        if (!fi.exists()) {
            return;
        }
        const QString parentDir = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
        if (QDir::cleanPath(parentDir) != QDir::cleanPath(m_currentDir)) {
            navigateTo(parentDir, true);
        }
        ensurePreviewLoaded();
        if (!fi.isDir()) {
            const QModelIndex idx = m_model->index(fi.absoluteFilePath());
            if (idx.isValid()) {
                m_treeView->setCurrentIndex(idx);
                m_gridView->setCurrentIndex(idx);
            }
            updatePreview(fi.absoluteFilePath());
        }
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
        m_gridView->setRootIndex(m_model->index(m_currentDir));
        m_treeView->doItemsLayout();
        m_gridView->doItemsLayout();
        refreshEmptyState();
        if (layout()) {
            layout()->activate();
        }
        QApplication::processEvents();
    }

private:
    bool m_previewMode = false;
    bool m_light = false;
    bool m_useArgbGlass = false;
    int m_glassAlpha = 255;
    bool m_showHidden = false;
    bool m_gridMode = false;
    VirtualPlace m_virtualPlace = VirtualPlace::None;
    ClipMode m_clipMode = ClipMode::None;
    QStringList m_clipPaths;
    QStringList m_history;
    QStringList m_starred;
    QStringList m_recent;
    int m_histIdx = -1;
    QString m_currentDir;
    QString m_previewedPath;
    QSet<QString> m_loadedDirs;

    GiriFileIconProvider m_iconProvider;
    QFileSystemModel* m_model = nullptr;
    QListWidget* m_sidebar = nullptr;
    QWidget* m_trashBar = nullptr;
    QWidget* m_crumbContainer = nullptr;
    QHBoxLayout* m_crumbLayout = nullptr;
    QLineEdit* m_pathEdit = nullptr;
    QPushButton* m_pathToggleBtn = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QStackedWidget* m_viewStack = nullptr;
    QTreeView* m_treeView = nullptr;
    QListView* m_gridView = nullptr;
    QListWidget* m_searchView = nullptr;
    QWidget* m_emptyPage = nullptr;
    QLabel* m_emptyTitle = nullptr;
    QLabel* m_emptySubtitle = nullptr;
    QLabel* m_statusLabel = nullptr;

    QPushButton* m_backBtn = nullptr;
    QPushButton* m_fwdBtn = nullptr;
    QPushButton* m_viewToggleBtn = nullptr;
    QPushButton* m_hiddenBtn = nullptr;
    QPushButton* m_previewToggleBtn = nullptr;
    QPushButton* m_pasteBtn = nullptr;
    QPushButton* m_starBtn = nullptr;

    // Integrated Preview Panel
    QWidget* m_previewPane = nullptr;
    QLabel* m_previewTitle = nullptr;
    QLabel* m_previewSubtitle = nullptr;
    QStackedWidget* m_previewStack = nullptr;
    QLabel* m_previewImage = nullptr;
    QPlainTextEdit* m_previewText = nullptr;
    QLabel* m_previewTextNote = nullptr;
    QLabel* m_previewFallbackIcon = nullptr;
    QLabel* m_previewFallbackTitle = nullptr;
    QLabel* m_previewFallbackBody = nullptr;
    QLabel* m_previewMeta = nullptr;
    QPushButton* m_previewOpenBtn = nullptr;

    void paintEvent(QPaintEvent* ev) override {
        if (m_useArgbGlass) {
            QPainter p(this);
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.fillRect(rect(), Qt::transparent);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            const QColor base = m_light ? QColor(238, 244, 252, m_glassAlpha)
                                        : QColor(8, 15, 30, m_glassAlpha);
            p.fillRect(rect(), base);
            p.setPen(m_light ? QColor(255, 255, 255, 160) : QColor(186, 230, 255, 42));
            p.drawLine(0, 0, width(), 0);
            return;
        }
        QWidget::paintEvent(ev);
    }

    void applyTheme() {
        const auto mode = m_light ? giri::glass::ThemeMode::Light : giri::glass::ThemeMode::Dark;
        const auto pal = giri::glass::tokens::paletteFor(mode);
        const int cardA = m_useArgbGlass ? std::clamp(m_glassAlpha + 10, 170, 224) : 255;
        const int listA = m_useArgbGlass ? std::clamp(m_glassAlpha + 26, 198, 238) : 255;
        const QString rootBg = m_useArgbGlass
            ? QStringLiteral("transparent")
            : (m_light ? QStringLiteral("#EEF2F7") : QStringLiteral("#060B17"));
        const QString sideBg = m_light
            ? QStringLiteral("rgba(241,245,252,%1)").arg(cardA)
            : QStringLiteral("rgba(13,24,46,%1)").arg(cardA);
        const QString panelBg = m_light
            ? QStringLiteral("rgba(255,255,255,%1)").arg(listA)
            : QStringLiteral("rgba(10,19,38,%1)").arg(listA);
        const QString cardBg = m_light
            ? QStringLiteral("rgba(248,250,252,%1)").arg(std::min(242, listA))
            : QStringLiteral("rgba(19,33,61,%1)").arg(std::min(230, cardA));
        const QString fg = pal.textPrimary.name();
        const QString muted = pal.textMuted.name();
        const QString border = m_light ? QStringLiteral("rgba(148,163,184,110)") : QStringLiteral("rgba(125,211,252,58)");
        setStyleSheet(QStringLiteral(
            "QWidget#Root { background: %1; color: %5; }"
            "QWidget#BarCard { background: %2; border: 1px solid %7; border-radius: 12px; }"
            "QListWidget#Sidebar { background: %2; color: %5; border: 1px solid %7; border-radius: 12px; padding: 6px; outline: 0; }"
            "QListWidget#Sidebar::item { color: %5; padding: 7px 10px; border-radius: 8px; margin: 1px 0; }"
            "QListWidget#Sidebar::item:hover { background: rgba(56,189,248,36); color: %5; }"
            "QListWidget#Sidebar::item:selected, QListWidget#Sidebar::item:selected:hover, QListWidget#Sidebar::item:selected:!active { background: rgba(37,99,235,222); color: #FFFFFF; font-weight: 600; }"
            "QTreeView, QListView, QListWidget#SearchResults { background: %3; color: %5; border: 1px solid %7; border-radius: 12px; outline: 0; }"
            "QTreeView::item { padding: 5px 6px; min-height: 24px; color: %5; }"
            "QTreeView::item:hover, QListView::item:hover, QListWidget#SearchResults::item:hover { background: rgba(56,189,248,32); color: %5; }"
            "QTreeView::item:selected, QListView::item:selected, QListWidget#SearchResults::item:selected, "
            "QTreeView::item:selected:hover, QListView::item:selected:hover, QListWidget#SearchResults::item:selected:hover, "
            "QTreeView::item:selected:!active, QListView::item:selected:!active, QListWidget#SearchResults::item:selected:!active "
            "{ background: rgba(37,99,235,218); color: #FFFFFF; border-radius: 6px; }"
            "QHeaderView::section { background: %2; color: %6; border: none; border-bottom: 1px solid %7; padding: 8px 10px; font-weight: 600; font-size: 12px; }"
            "QWidget#PreviewPane, QWidget#EmptyPage { background: %2; border: 1px solid %7; border-radius: 12px; }"
            "QPlainTextEdit#PreviewText { background: %4; color: %5; border: 1px solid %7; border-radius: 10px; padding: 8px; font-family: monospace; font-size: 11px; }"
            "QLineEdit { background: %3; color: %5; border: 1px solid %7; border-radius: 8px; padding: 6px 10px; }"
            "QLineEdit:focus { border-color: #38BDF8; }"
            "QPushButton { background: %4; color: %5; border: 1px solid %7; border-radius: 8px; padding: 5px 11px; font-weight: 600; font-size: 12px; }"
            "QPushButton:hover { background: rgba(37,99,235,195); border-color: #38BDF8; color: #FFFFFF; }"
            "QPushButton:checked { background: rgba(37,99,235,220); border-color: #38BDF8; color: #FFFFFF; }"
            "QPushButton:disabled { color: %6; border-color: rgba(148,163,184,38); }"
            "QPushButton#Crumb { background: transparent; border: none; padding: 4px 6px; font-weight: 600; border-radius: 6px; }"
            "QPushButton#Crumb:hover { background: rgba(56,189,248,42); color: %5; }"
            "QPushButton#WrapToggle { font-size: 11px; padding: 1px 8px; border-radius: 6px; }"
            "QPushButton#WrapToggle:checked { background: rgba(14,165,233,70); border-color: #38BDF8; color: %5; }"
            "QPushButton#Primary { background: #2563EB; border-color: #38BDF8; color: #FFFFFF; }"
            "QLabel { color: %5; background: transparent; border: none; }"
            "QLabel#Muted { color: %6; font-size: 11px; }"
            "QMenu { background: %2; color: %5; border: 1px solid %7; border-radius: 10px; padding: 5px; }"
            "QMenu::item { padding: 6px 14px; border-radius: 6px; }"
            "QMenu::item:selected { background: #2563EB; color: #FFFFFF; }"
            "QMessageBox, QInputDialog, QDialog { background: %2; color: %5; }"
            "QMessageBox QLabel, QInputDialog QLabel, QDialog QLabel { color: %5; }"
            "QScrollBar:vertical { background: transparent; width: 8px; margin: 2px; }"
            "QScrollBar::handle:vertical { background: rgba(148,163,184,105); border-radius: 4px; min-height: 24px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
            "QScrollBar:horizontal { background: transparent; height: 8px; margin: 2px; }"
            "QScrollBar::handle:horizontal { background: rgba(148,163,184,105); border-radius: 4px; min-width: 24px; }"
            "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
            "QSplitter::handle { background: transparent; width: 6px; }"
        ).arg(rootBg, sideBg, panelBg, cardBg, fg, muted, border));
        if (m_previewImage) {
            m_previewImage->setStyleSheet(m_light
                ? QStringLiteral("background: rgba(241,245,249,%1); border: 1px solid %2; border-radius: 10px; padding: 8px;").arg(cardA).arg(border)
                : QStringLiteral("background: rgba(6,11,23,%1); border: 1px solid %2; border-radius: 10px; padding: 8px;").arg(cardA).arg(border));
        }
        if (m_previewMeta) {
            m_previewMeta->setStyleSheet(QStringLiteral("background: %1; border: 1px solid %2; border-radius: 10px; padding: 10px; font-size: 11px; color: %3;").arg(cardBg, border, fg));
        }
        if (m_sidebar) {
            for (int i = 0; i < m_sidebar->count(); ++i) {
                QListWidgetItem* it = m_sidebar->item(i);
                const QString kind = it ? it->data(Qt::UserRole + 2).toString() : QString();
                if (!kind.isEmpty()) {
                    it->setIcon(renderGlyphIcon(kind, 20, m_light));
                }
            }
        }
    }

    void buildUi() {
        setObjectName(QStringLiteral("Root"));
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(14, 12, 14, 10);
        root->setSpacing(8);

        // Primary Toolbar: nav + breadcrumb/path + search + view toggles
        auto* navBar = new QWidget;
        navBar->setObjectName(QStringLiteral("BarCard"));
        auto* nav = new QHBoxLayout(navBar);
        nav->setContentsMargins(8, 6, 8, 6);
        nav->setSpacing(6);

        m_backBtn = new QPushButton(QStringLiteral("←"));
        m_backBtn->setToolTip(QStringLiteral("Back"));
        m_backBtn->setAccessibleName(QStringLiteral("Back"));
        m_backBtn->setFixedWidth(32);
        m_fwdBtn = new QPushButton(QStringLiteral("→"));
        m_fwdBtn->setToolTip(QStringLiteral("Forward"));
        m_fwdBtn->setAccessibleName(QStringLiteral("Forward"));
        m_fwdBtn->setFixedWidth(32);
        auto* upBtn = new QPushButton(QStringLiteral("↑"));
        upBtn->setToolTip(QStringLiteral("Parent folder (Alt+Up)"));
        upBtn->setAccessibleName(QStringLiteral("Parent folder"));
        upBtn->setFixedWidth(32);
        auto* refreshBtn = new QPushButton(QStringLiteral("↻"));
        refreshBtn->setToolTip(QStringLiteral("Refresh (F5)"));
        refreshBtn->setAccessibleName(QStringLiteral("Refresh folder"));
        refreshBtn->setFixedWidth(32);

        m_crumbContainer = new QWidget;
        m_crumbLayout = new QHBoxLayout(m_crumbContainer);
        m_crumbLayout->setContentsMargins(4, 0, 4, 0);
        m_crumbLayout->setSpacing(2);

        m_pathEdit = new QLineEdit;
        m_pathEdit->setPlaceholderText(QStringLiteral("Enter folder path and press Enter..."));
        m_pathEdit->setAccessibleName(QStringLiteral("Folder path"));
        m_pathEdit->hide();

        m_pathToggleBtn = new QPushButton(QStringLiteral("Path"));
        m_pathToggleBtn->setCheckable(true);
        m_pathToggleBtn->setToolTip(QStringLiteral("Toggle editable path bar"));
        m_pathToggleBtn->setAccessibleName(QStringLiteral("Toggle editable path bar"));

        m_searchEdit = new QLineEdit;
        m_searchEdit->setFixedWidth(195);
        m_searchEdit->setPlaceholderText(QStringLiteral("Search files..."));
        m_searchEdit->setAccessibleName(QStringLiteral("Search files"));

        m_hiddenBtn = new QPushButton(QStringLiteral("Hidden"));
        m_hiddenBtn->setCheckable(true);
        m_hiddenBtn->setAccessibleName(QStringLiteral("Show hidden files"));
        m_viewToggleBtn = new QPushButton(QStringLiteral("Grid"));
        m_viewToggleBtn->setAccessibleName(QStringLiteral("Toggle grid or list view"));
        m_previewToggleBtn = new QPushButton(QStringLiteral("Preview"));
        m_previewToggleBtn->setAccessibleName(QStringLiteral("Toggle preview pane"));
        m_previewToggleBtn->setCheckable(true);
        m_previewToggleBtn->setChecked(true);

        nav->addWidget(m_backBtn);
        nav->addWidget(m_fwdBtn);
        nav->addWidget(upBtn);
        nav->addWidget(refreshBtn);
        nav->addWidget(m_crumbContainer, 1);
        nav->addWidget(m_pathEdit, 1);
        nav->addWidget(m_pathToggleBtn);
        nav->addWidget(m_searchEdit);
        nav->addWidget(m_hiddenBtn);
        nav->addWidget(m_viewToggleBtn);
        nav->addWidget(m_previewToggleBtn);
        root->addWidget(navBar);

        // Compact secondary file-operations bar
        auto* actions = new QHBoxLayout;
        actions->setContentsMargins(2, 0, 2, 0);
        actions->setSpacing(6);
        auto* newDirBtn = new QPushButton(QStringLiteral("+ Folder"));
        newDirBtn->setObjectName(QStringLiteral("Primary"));
        auto* newFileBtn = new QPushButton(QStringLiteral("+ File"));
        auto* renameBtn = new QPushButton(QStringLiteral("Rename"));
        auto* copyBtn = new QPushButton(QStringLiteral("Copy"));
        auto* cutBtn = new QPushButton(QStringLiteral("Cut"));
        m_pasteBtn = new QPushButton(QStringLiteral("Paste"));
        m_pasteBtn->setEnabled(false);
        m_starBtn = new QPushButton(QStringLiteral("Star"));
        auto* trashBtn = new QPushButton(QStringLiteral("Delete"));
        auto* propsBtn = new QPushButton(QStringLiteral("Info"));
        actions->addWidget(newDirBtn);
        actions->addWidget(newFileBtn);
        actions->addSpacing(4);
        actions->addWidget(renameBtn);
        actions->addWidget(copyBtn);
        actions->addWidget(cutBtn);
        actions->addWidget(m_pasteBtn);
        actions->addWidget(m_starBtn);
        actions->addWidget(trashBtn);
        actions->addWidget(propsBtn);
        actions->addStretch();
        root->addLayout(actions);

        // Trash-specific action bar (shown only inside Trash virtual view)
        m_trashBar = new QWidget;
        m_trashBar->setObjectName(QStringLiteral("BarCard"));
        auto* tLay = new QHBoxLayout(m_trashBar);
        tLay->setContentsMargins(10, 6, 10, 6);
        tLay->setSpacing(8);
        auto* tNote = new QLabel(QStringLiteral("Trash — Restore items to their original location or empty permanently."));
        tNote->setObjectName(QStringLiteral("Muted"));
        auto* restoreBtn = new QPushButton(QStringLiteral("Restore Selected"));
        restoreBtn->setObjectName(QStringLiteral("Primary"));
        auto* restoreAllBtn = new QPushButton(QStringLiteral("Restore All"));
        auto* emptyTrashBtn = new QPushButton(QStringLiteral("Empty Trash"));
        tLay->addWidget(tNote, 1);
        tLay->addWidget(restoreBtn);
        tLay->addWidget(restoreAllBtn);
        tLay->addWidget(emptyTrashBtn);
        m_trashBar->hide();
        root->addWidget(m_trashBar);
        connect(restoreBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionRestoreTrash);
        connect(restoreAllBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionRestoreAllTrash);
        connect(emptyTrashBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionEmptyTrash);

        // Main 3-column splitter: Sidebar | Content Stack | Preview Panel
        auto* splitter = new QSplitter(Qt::Horizontal);

        auto* sb = new GiriTrashSidebar;
        sb->onDropToTrash = [this](const QStringList& paths) { movePathsToTrashWithUi(paths); };
        sb->onDropToFolder = [this](const QString& destDir, const QStringList& paths) {
            for (const QString& p : paths) {
                const auto res = FileOpsModel::moveEntry(p.toStdString(), destDir.toStdString());
                if (!res.ok) {
                    QMessageBox::warning(this, QStringLiteral("Move Failed"), QString::fromStdString(res.error));
                    break;
                }
            }
            populateSidebar();
            refreshEmptyState();
            updateStatus();
        };
        m_sidebar = sb;
        m_sidebar->setObjectName(QStringLiteral("Sidebar"));
        m_sidebar->setIconSize(QSize(18, 18));
        m_sidebar->setMinimumWidth(155);
        m_sidebar->setMaximumWidth(250);
        splitter->addWidget(m_sidebar);

        m_viewStack = new QStackedWidget;
        m_treeView = new QTreeView;
        m_treeView->setModel(m_model);
        m_treeView->setSortingEnabled(true);
        m_treeView->sortByColumn(0, Qt::AscendingOrder);
        m_treeView->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_treeView->setUniformRowHeights(true);
        m_treeView->setIconSize(QSize(20, 20));
        m_treeView->setAlternatingRowColors(false);
        m_treeView->setRootIsDecorated(false);
        m_treeView->setDragEnabled(true);
        m_treeView->setAcceptDrops(true);
        m_treeView->setDragDropMode(QAbstractItemView::DragDrop);
        m_treeView->setDefaultDropAction(Qt::MoveAction);
        m_treeView->setDragDropOverwriteMode(false);
        m_treeView->setDropIndicatorShown(true);
        m_treeView->setContextMenuPolicy(Qt::CustomContextMenu);
        m_treeView->header()->setStretchLastSection(true);
        m_treeView->setColumnWidth(0, 310);
        m_treeView->setColumnWidth(1, 90);
        m_treeView->setColumnWidth(2, 130);

        m_gridView = new QListView;
        m_gridView->setModel(m_model);
        m_gridView->setViewMode(QListView::IconMode);
        m_gridView->setMovement(QListView::Static);
        m_gridView->setResizeMode(QListView::Adjust);
        m_gridView->setGridSize(QSize(128, 102));
        m_gridView->setIconSize(QSize(42, 42));
        m_gridView->setWordWrap(true);
        m_gridView->setSpacing(6);
        m_gridView->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_gridView->setDragEnabled(true);
        m_gridView->setAcceptDrops(true);
        m_gridView->setDragDropMode(QAbstractItemView::DragDrop);
        m_gridView->setDefaultDropAction(Qt::MoveAction);
        m_gridView->setDragDropOverwriteMode(false);
        m_gridView->setDropIndicatorShown(true);
        m_gridView->setContextMenuPolicy(Qt::CustomContextMenu);

        m_searchView = new QListWidget;
        m_searchView->setObjectName(QStringLiteral("SearchResults"));
        m_searchView->setIconSize(QSize(22, 22));
        m_searchView->setDragEnabled(true);
        m_searchView->setDragDropMode(QAbstractItemView::DragOnly);
        m_searchView->setContextMenuPolicy(Qt::CustomContextMenu);

        m_emptyPage = new QWidget;
        m_emptyPage->setObjectName(QStringLiteral("EmptyPage"));
        auto* empLay = new QVBoxLayout(m_emptyPage);
        empLay->addStretch();
        auto* empIc = new QLabel;
        empIc->setAlignment(Qt::AlignCenter);
        empIc->setPixmap(renderGlyphIcon(QStringLiteral("folder"), 48).pixmap(48, 48));
        m_emptyTitle = new QLabel(QStringLiteral("This folder is empty"));
        m_emptyTitle->setAlignment(Qt::AlignCenter);
        m_emptyTitle->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
        m_emptySubtitle = new QLabel(QStringLiteral("Create a folder or file, or drop items here."));
        m_emptySubtitle->setObjectName(QStringLiteral("Muted"));
        m_emptySubtitle->setAlignment(Qt::AlignCenter);
        empLay->addWidget(empIc);
        empLay->addSpacing(8);
        empLay->addWidget(m_emptyTitle);
        empLay->addWidget(m_emptySubtitle);
        empLay->addStretch();

        m_viewStack->addWidget(m_treeView);
        m_viewStack->addWidget(m_gridView);
        m_viewStack->addWidget(m_searchView);
        m_viewStack->addWidget(m_emptyPage);
        splitter->addWidget(m_viewStack);

        buildPreviewPane();
        splitter->addWidget(m_previewPane);
        splitter->setStretchFactor(0, 0);
        splitter->setStretchFactor(1, 1);
        splitter->setStretchFactor(2, 0);
        splitter->setSizes({200, 720, 300});
        root->addWidget(splitter, 1);

        m_statusLabel = new QLabel;
        m_statusLabel->setObjectName(QStringLiteral("Muted"));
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
            if (m_virtualPlace == VirtualPlace::None && d.cdUp()) {
                navigateTo(d.absolutePath(), true);
            }
        });
        connect(refreshBtn, &QPushButton::clicked, this, [this] {
            populateSidebar();
            if (m_virtualPlace == VirtualPlace::Recent) showVirtualPlace(VirtualPlace::Recent);
            else if (m_virtualPlace == VirtualPlace::Starred) showVirtualPlace(VirtualPlace::Starred);
            else {
                refreshEmptyState();
                updateStatus();
            }
        });
        connect(m_pathToggleBtn, &QPushButton::toggled, this, [this](bool editing) {
            m_crumbContainer->setVisible(!editing);
            m_pathEdit->setVisible(editing);
            if (editing) {
                m_pathEdit->setText(m_currentDir);
                m_pathEdit->setFocus();
                m_pathEdit->selectAll();
            }
        });
        connect(m_pathEdit, &QLineEdit::returnPressed, this, [this] {
            const QString target = m_pathEdit->text().trimmed();
            if (QFileInfo(target).isDir()) {
                m_pathToggleBtn->setChecked(false);
                navigateTo(target, true);
            } else {
                QMessageBox::warning(this, QStringLiteral("Invalid Folder"),
                                     QStringLiteral("Folder does not exist or is unavailable:\n%1").arg(target));
            }
        });
        connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString& q) { runSearch(q); });
        connect(m_hiddenBtn, &QPushButton::toggled, this, [this](bool checked) {
            m_showHidden = checked;
            applyFilters();
            refreshEmptyState();
            updateStatus();
        });
        connect(m_viewToggleBtn, &QPushButton::clicked, this, [this] { setGridMode(!m_gridMode); });
        connect(m_previewToggleBtn, &QPushButton::toggled, this, [this](bool on) { m_previewPane->setVisible(on); });

        connect(m_sidebar, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
            const QString kind = item->data(Qt::UserRole + 1).toString();
            if (kind == QStringLiteral("recent")) {
                showVirtualPlace(VirtualPlace::Recent);
                return;
            }
            if (kind == QStringLiteral("starred")) {
                showVirtualPlace(VirtualPlace::Starred);
                return;
            }
            if (kind == QStringLiteral("trash")) {
                showVirtualPlace(VirtualPlace::Trash);
                return;
            }
            const QString path = item->data(Qt::UserRole).toString();
            if (!path.isEmpty()) {
                m_searchEdit->clear();
                navigateTo(path, true);
            }
        });

        connect(m_treeView, &QTreeView::activated, this, [this](const QModelIndex& idx) { activateIndex(idx); });
        connect(m_gridView, &QListView::activated, this, [this](const QModelIndex& idx) { activateIndex(idx); });
        connect(m_treeView->selectionModel(), &QItemSelectionModel::currentChanged, this,
                [this](const QModelIndex& cur, const QModelIndex&) {
                    if (cur.isValid()) updatePreview(m_model->filePath(cur));
                });
        connect(m_gridView->selectionModel(), &QItemSelectionModel::currentChanged, this,
                [this](const QModelIndex& cur, const QModelIndex&) {
                    if (cur.isValid()) updatePreview(m_model->filePath(cur));
                });
        connect(m_searchView, &QListWidget::currentItemChanged, this,
                [this](QListWidgetItem* cur, QListWidgetItem*) {
                    if (cur) updatePreview(cur->data(Qt::UserRole).toString());
                });
        connect(m_searchView, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
            if (m_virtualPlace == VirtualPlace::Trash) {
                actionRestoreTrash();
                return;
            }
            const QString path = item->data(Qt::UserRole).toString();
            QFileInfo fi(path);
            if (fi.isDir()) {
                m_searchEdit->clear();
                navigateTo(path, true);
            } else if (fi.exists()) {
                recordRecent(path);
                (void)QDesktopServices::openUrl(QUrl::fromLocalFile(path));
            }
        });

        connect(m_treeView, &QTreeView::customContextMenuRequested, this, [this](const QPoint& pos) {
            showContextMenu(m_treeView->viewport()->mapToGlobal(pos));
        });
        connect(m_gridView, &QListView::customContextMenuRequested, this, [this](const QPoint& pos) {
            showContextMenu(m_gridView->viewport()->mapToGlobal(pos));
        });
        connect(m_searchView, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            showContextMenu(m_searchView->viewport()->mapToGlobal(pos));
        });

        connect(newDirBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionNewFolder);
        connect(newFileBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionNewFile);
        connect(renameBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionRename);
        connect(copyBtn, &QPushButton::clicked, this, [this] { actionClipboard(ClipMode::Copy); });
        connect(cutBtn, &QPushButton::clicked, this, [this] { actionClipboard(ClipMode::Cut); });
        connect(m_pasteBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionPaste);
        connect(m_starBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionToggleStar);
        connect(trashBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionDelete);
        connect(propsBtn, &QPushButton::clicked, this, &GiriFilesWindow::actionProperties);
    }

    void buildPreviewPane() {
        m_previewPane = new QWidget;
        m_previewPane->setObjectName(QStringLiteral("PreviewPane"));
        m_previewPane->setMinimumWidth(205);
        m_previewPane->setMaximumWidth(390);
        auto* lay = new QVBoxLayout(m_previewPane);
        lay->setContentsMargins(14, 14, 14, 14);
        lay->setSpacing(10);

        m_previewTitle = new QLabel(QStringLiteral("Preview"));
        m_previewTitle->setWordWrap(true);
        m_previewTitle->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700;"));
        m_previewSubtitle = new QLabel(QStringLiteral("Select a file to inspect it safely."));
        m_previewSubtitle->setObjectName(QStringLiteral("Muted"));
        m_previewSubtitle->setWordWrap(true);
        lay->addWidget(m_previewTitle);
        lay->addWidget(m_previewSubtitle);

        m_previewStack = new QStackedWidget;

        // 0: Image / PDF rendered preview
        m_previewImage = new QLabel;
        m_previewImage->setAlignment(Qt::AlignCenter);
        m_previewImage->setMinimumHeight(210);
        m_previewImage->setStyleSheet(QStringLiteral("background: rgba(6,11,23,200); border-radius: 10px; padding: 8px;"));
        m_previewStack->addWidget(m_previewImage);

        // 1: Read-only text preview
        auto* textWrap = new QWidget;
        auto* tLay = new QVBoxLayout(textWrap);
        tLay->setContentsMargins(0, 0, 0, 0);
        tLay->setSpacing(4);
        m_previewText = new QPlainTextEdit;
        m_previewText->setObjectName(QStringLiteral("PreviewText"));
        m_previewText->setReadOnly(true);
        m_previewText->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        auto* noteRow = new QHBoxLayout;
        noteRow->setContentsMargins(0, 0, 0, 0);
        noteRow->setSpacing(6);
        m_previewTextNote = new QLabel;
        m_previewTextNote->setObjectName(QStringLiteral("Muted"));
        m_previewTextNote->setWordWrap(true);
        auto* wrapBtn = new QPushButton(QStringLiteral("Wrap"));
        wrapBtn->setObjectName(QStringLiteral("WrapToggle"));
        wrapBtn->setCheckable(true);
        wrapBtn->setChecked(true);
        wrapBtn->setFixedHeight(22);
        wrapBtn->setToolTip(QStringLiteral("Toggle soft word wrapping in this read-only text preview."));
        connect(wrapBtn, &QPushButton::toggled, this, [this](bool on) {
            m_previewText->setLineWrapMode(on ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
        });
        noteRow->addWidget(m_previewTextNote, 1);
        noteRow->addWidget(wrapBtn, 0, Qt::AlignTop);
        tLay->addWidget(m_previewText, 1);
        tLay->addLayout(noteRow);
        m_previewStack->addWidget(textWrap);

        // 2: Honest unsupported / empty fallback
        auto* fbWrap = new QWidget;
        auto* fLay = new QVBoxLayout(fbWrap);
        fLay->addStretch();
        m_previewFallbackIcon = new QLabel;
        m_previewFallbackIcon->setAlignment(Qt::AlignCenter);
        m_previewFallbackIcon->setPixmap(renderGlyphIcon(QStringLiteral("other"), 48).pixmap(48, 48));
        m_previewFallbackTitle = new QLabel(QStringLiteral("No file selected"));
        m_previewFallbackTitle->setAlignment(Qt::AlignCenter);
        m_previewFallbackTitle->setStyleSheet(QStringLiteral("font-weight: 700; font-size: 13px;"));
        m_previewFallbackBody = new QLabel(QStringLiteral("Click any item to see metadata and a read-only preview."));
        m_previewFallbackBody->setObjectName(QStringLiteral("Muted"));
        m_previewFallbackBody->setAlignment(Qt::AlignCenter);
        m_previewFallbackBody->setWordWrap(true);
        fLay->addWidget(m_previewFallbackIcon);
        fLay->addSpacing(6);
        fLay->addWidget(m_previewFallbackTitle);
        fLay->addWidget(m_previewFallbackBody);
        fLay->addStretch();
        m_previewStack->addWidget(fbWrap);

        m_previewStack->setCurrentIndex(2);
        lay->addWidget(m_previewStack, 1);

        m_previewMeta = new QLabel;
        m_previewMeta->setObjectName(QStringLiteral("Muted"));
        m_previewMeta->setWordWrap(true);
        m_previewMeta->setStyleSheet(QStringLiteral("background: rgba(16,28,54,180); border-radius: 10px; padding: 10px; font-size: 11px; color: #CBD5E1;"));
        m_previewMeta->hide();
        lay->addWidget(m_previewMeta);

        m_previewOpenBtn = new QPushButton(QStringLiteral("Open"));
        m_previewOpenBtn->setObjectName(QStringLiteral("Primary"));
        m_previewOpenBtn->setEnabled(false);
        connect(m_previewOpenBtn, &QPushButton::clicked, this, [this]() {
            if (!m_previewedPath.isEmpty()) {
                QFileInfo fi(m_previewedPath);
                if (fi.isDir()) {
                    navigateTo(m_previewedPath, true);
                } else if (fi.exists()) {
                    recordRecent(m_previewedPath);
                    (void)QDesktopServices::openUrl(QUrl::fromLocalFile(m_previewedPath));
                }
            }
        });
        lay->addWidget(m_previewOpenBtn);
    }

    void setupShortcuts() {
        auto* scRefresh = new QShortcut(QKeySequence(Qt::Key_F5), this);
        connect(scRefresh, &QShortcut::activated, this, [this] {
            populateSidebar();
            refreshEmptyState();
            updateStatus();
        });
        auto* scRename = new QShortcut(QKeySequence(Qt::Key_F2), this);
        connect(scRename, &QShortcut::activated, this, &GiriFilesWindow::actionRename);
        auto* scDel = new QShortcut(QKeySequence(Qt::Key_Delete), this);
        connect(scDel, &QShortcut::activated, this, &GiriFilesWindow::actionDelete);
        auto* scCopy = new QShortcut(QKeySequence::Copy, this);
        connect(scCopy, &QShortcut::activated, this, [this] { actionClipboard(ClipMode::Copy); });
        auto* scCut = new QShortcut(QKeySequence::Cut, this);
        connect(scCut, &QShortcut::activated, this, [this] { actionClipboard(ClipMode::Cut); });
        auto* scPaste = new QShortcut(QKeySequence::Paste, this);
        connect(scPaste, &QShortcut::activated, this, &GiriFilesWindow::actionPaste);
        auto* scHidden = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_H), this);
        connect(scHidden, &QShortcut::activated, this, [this] { m_hiddenBtn->toggle(); });
        auto* scFind = new QShortcut(QKeySequence::Find, this);
        connect(scFind, &QShortcut::activated, this, [this] { m_searchEdit->setFocus(); m_searchEdit->selectAll(); });
        auto* scSelAll = new QShortcut(QKeySequence::SelectAll, this);
        connect(scSelAll, &QShortcut::activated, this, &GiriFilesWindow::actionSelectAll);
        auto* scPreview = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_P), this);
        connect(scPreview, &QShortcut::activated, this, [this] { m_previewToggleBtn->toggle(); });
        auto* scUp = new QShortcut(QKeySequence(Qt::ALT | Qt::Key_Up), this);
        connect(scUp, &QShortcut::activated, this, [this] {
            QDir d(m_currentDir);
            if (m_virtualPlace == VirtualPlace::None && d.cdUp()) navigateTo(d.absolutePath(), true);
        });
    }

    void addPlace(const QString& label, const QString& path, const QString& iconKind, const QString& virtualKind = {}) {
        if (virtualKind.isEmpty() && (path.isEmpty() || !QFileInfo(path).isDir())) {
            return;
        }
        auto* item = new QListWidgetItem(renderGlyphIcon(iconKind, 20, m_light), label, m_sidebar);
        item->setData(Qt::UserRole, path);
        item->setData(Qt::UserRole + 1, virtualKind);
        item->setData(Qt::UserRole + 2, iconKind);
        item->setToolTip(virtualKind.isEmpty() ? path : label);
    }

    void populateSidebar() {
        m_sidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_sidebar->setTextElideMode(Qt::ElideMiddle);
        m_sidebar->clear();
        addPlace(QStringLiteral("Home"), QDir::homePath(), QStringLiteral("home"));
        addPlace(QStringLiteral("Recent"), QString(), QStringLiteral("recent"), QStringLiteral("recent"));
        addPlace(QStringLiteral("Starred (%1)").arg(m_starred.size()), QString(), QStringLiteral("star"), QStringLiteral("starred"));
        addPlace(QStringLiteral("Desktop"), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation), QStringLiteral("desktop"));
        addPlace(QStringLiteral("Documents"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), QStringLiteral("docs"));
        addPlace(QStringLiteral("Downloads"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), QStringLiteral("downloads"));
        addPlace(QStringLiteral("Pictures"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), QStringLiteral("pictures"));
        addPlace(QStringLiteral("Music"), QStandardPaths::writableLocation(QStandardPaths::MusicLocation), QStringLiteral("music"));
        addPlace(QStringLiteral("Videos"), QStandardPaths::writableLocation(QStandardPaths::MoviesLocation), QStringLiteral("videos"));
        const std::size_t trashCount = FileOpsModel::trashItemCount();
        addPlace(QStringLiteral("Trash (%1)").arg(trashCount), QString(),
                 trashCount > 0U ? QStringLiteral("trash-full") : QStringLiteral("trash"),
                 QStringLiteral("trash"));
        addPlace(QStringLiteral("Root (/)"), QDir::rootPath(), QStringLiteral("drive"));

        for (const QStorageInfo& vol : QStorageInfo::mountedVolumes()) {
            if (!vol.isValid() || !vol.isReady()) {
                continue;
            }
            const QString rootP = QDir::cleanPath(vol.rootPath());
            const QByteArray fsType = vol.fileSystemType().toLower();
            if (rootP == QStringLiteral("/") ||
                rootP.startsWith(QStringLiteral("/proc")) ||
                rootP.startsWith(QStringLiteral("/sys")) ||
                rootP.startsWith(QStringLiteral("/dev")) ||
                rootP.startsWith(QStringLiteral("/run")) ||
                rootP.startsWith(QStringLiteral("/usr/lib/live")) ||
                rootP.startsWith(QStringLiteral("/lib/live")) ||
                rootP.startsWith(QStringLiteral("/tmp")) ||
                rootP.startsWith(QStringLiteral("/var/tmp")) ||
                rootP.startsWith(QStringLiteral("/boot/efi")) ||
                rootP.startsWith(QStringLiteral("/__")) ||
                rootP.startsWith(QStringLiteral("/github/")) ||
                fsType == "squashfs" || fsType == "overlay" || fsType == "tmpfs" ||
                fsType == "devtmpfs" || fsType == "ramfs" || fsType == "proc" ||
                fsType == "sysfs" || fsType == "efivarfs") {
                continue;
            }
            const QString devStr = QString::fromLatin1(vol.device());
            if (devStr.startsWith(QStringLiteral("/dev/loop"))) {
                continue;
            }
            const QString volName = vol.displayName().isEmpty() ? rootP : vol.displayName();
            if (volName.contains(QStringLiteral("GIRI_OS_01_GENESIS"), Qt::CaseInsensitive) &&
                !rootP.startsWith(QStringLiteral("/media")) && !rootP.startsWith(QStringLiteral("/mnt"))) {
                continue;
            }
            const QString avail = QString::fromStdString(
                FileOpsModel::humanReadableSize(static_cast<std::uint64_t>(std::max<qint64>(0, vol.bytesAvailable()))));
            addPlace(volName + QStringLiteral(" (") + avail + QStringLiteral(")"), rootP, QStringLiteral("drive"));
        }
    }

    void rebuildBreadcrumbs() {
        while (QLayoutItem* item = m_crumbLayout->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        if (m_virtualPlace != VirtualPlace::None) {
            const QString title = (m_virtualPlace == VirtualPlace::Recent) ? QStringLiteral("Recent Files")
                                : (m_virtualPlace == VirtualPlace::Starred) ? QStringLiteral("Starred Items")
                                : QStringLiteral("Trash");
            auto* lbl = new QLabel(title);
            lbl->setStyleSheet(QStringLiteral("font-weight: 700; padding: 0 6px;"));
            m_crumbLayout->addWidget(lbl);
            m_crumbLayout->addStretch();
            return;
        }
        const QString clean = QDir::cleanPath(m_currentDir);
        const QStringList parts = clean.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        auto* rootBtn = new QPushButton(QStringLiteral("/"));
        rootBtn->setObjectName(QStringLiteral("Crumb"));
        connect(rootBtn, &QPushButton::clicked, this, [this] { navigateTo(QDir::rootPath(), true); });
        m_crumbLayout->addWidget(rootBtn);

        QString accum;
        const int startIdx = std::max(0, static_cast<int>(parts.size()) - 5);
        if (startIdx > 0) {
            auto* ell = new QLabel(QStringLiteral("…"));
            ell->setObjectName(QStringLiteral("Muted"));
            m_crumbLayout->addWidget(ell);
        }
        for (int i = 0; i < parts.size(); ++i) {
            accum += QLatin1Char('/') + parts[i];
            if (i < startIdx) continue;
            auto* sep = new QLabel(QStringLiteral("›"));
            sep->setObjectName(QStringLiteral("Muted"));
            m_crumbLayout->addWidget(sep);
            auto* b = new QPushButton(parts[i]);
            b->setObjectName(QStringLiteral("Crumb"));
            const QString target = accum;
            connect(b, &QPushButton::clicked, this, [this, target] { navigateTo(target, true); });
            m_crumbLayout->addWidget(b);
        }
        m_crumbLayout->addStretch();
    }

    void showVirtualPlace(VirtualPlace vp) {
        m_virtualPlace = vp;
        m_searchView->clear();
        if (m_trashBar) {
            m_trashBar->setVisible(vp == VirtualPlace::Trash);
        }
        int shown = 0;
        if (vp == VirtualPlace::Trash) {
            const auto entries = FileOpsModel::listTrash();
            for (const auto& e : entries) {
                const QString orig = e.originalPath.empty() ? QStringLiteral("(unknown original path)") : QString::fromStdString(e.originalPath);
                const QString sz = e.isDirectory ? QStringLiteral("Folder") : QString::fromStdString(FileOpsModel::humanReadableSize(e.sizeBytes));
                const QString label = QStringLiteral("%1  —  %2  (%3 • %4)")
                    .arg(QString::fromStdString(e.id), orig, sz,
                         e.deletionDate.empty() ? QStringLiteral("date unknown") : QString::fromStdString(e.deletionDate));
                auto* item = new QListWidgetItem(
                    renderGlyphIcon(e.isDirectory ? QStringLiteral("folder") : QStringLiteral("file"), 22),
                    label, m_searchView);
                item->setData(Qt::UserRole, QString::fromStdString(e.filesPath));
                item->setData(Qt::UserRole + 2, QString::fromStdString(e.id));
                ++shown;
            }
            rebuildBreadcrumbs();
            if (shown == 0) {
                m_emptyTitle->setText(QStringLiteral("Trash is empty"));
                m_emptySubtitle->setText(QStringLiteral("Deleted items appear here and can be restored anytime before emptying Trash."));
                m_viewStack->setCurrentWidget(m_emptyPage);
            } else {
                m_viewStack->setCurrentWidget(m_searchView);
            }
            m_statusLabel->setText(QStringLiteral("%1 item(s) in Trash").arg(shown));
            return;
        }
        const QStringList& src = (vp == VirtualPlace::Recent) ? m_recent : m_starred;
        shown = 0;
        for (const QString& path : src) {
            QFileInfo fi(path);
            if (!fi.exists()) continue;
            auto* item = new QListWidgetItem(m_iconProvider.icon(fi),
                                             fi.fileName() + QStringLiteral("  —  ") + fi.absolutePath(),
                                             m_searchView);
            item->setData(Qt::UserRole, fi.absoluteFilePath());
            ++shown;
        }
        rebuildBreadcrumbs();
        if (shown == 0) {
            m_emptyTitle->setText(vp == VirtualPlace::Recent ? QStringLiteral("No recent files yet") : QStringLiteral("No starred items yet"));
            m_emptySubtitle->setText(vp == VirtualPlace::Recent
                ? QStringLiteral("Files you open appear here automatically.")
                : QStringLiteral("Select a file or folder and click Star to keep it handy."));
            m_viewStack->setCurrentWidget(m_emptyPage);
        } else {
            m_viewStack->setCurrentWidget(m_searchView);
        }
        m_statusLabel->setText(QStringLiteral("%1 item(s) in %2").arg(shown).arg(vp == VirtualPlace::Recent ? QStringLiteral("Recent") : QStringLiteral("Starred")));
    }

    void applyFilters() {
        QDir::Filters f = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot | QDir::AllDirs;
        if (m_showHidden) {
            f |= QDir::Hidden;
        }
        m_model->setFilter(f);
    }

    void refreshEmptyState() {
        if (m_virtualPlace != VirtualPlace::None || !m_searchEdit->text().trimmed().isEmpty()) {
            return;
        }
        QDir d(m_currentDir);
        QDir::Filters f = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot;
        if (m_showHidden) f |= QDir::Hidden;
        if (d.entryList(f).isEmpty()) {
            m_emptyTitle->setText(QStringLiteral("This folder is empty"));
            m_emptySubtitle->setText(QStringLiteral("Click + Folder or + File above to create an item here."));
            m_viewStack->setCurrentWidget(m_emptyPage);
        } else {
            m_viewStack->setCurrentWidget(m_gridMode ? static_cast<QWidget*>(m_gridView) : static_cast<QWidget*>(m_treeView));
        }
    }

    void navigateTo(const QString& dirPath, bool pushHistory) {
        QFileInfo fi(dirPath);
        if (!fi.isDir() || !fi.isReadable()) {
            QMessageBox::warning(this, QStringLiteral("Cannot Open Folder"),
                                 QStringLiteral("Permission denied or missing folder:\n%1").arg(dirPath));
            return;
        }
        m_virtualPlace = VirtualPlace::None;
        if (m_trashBar) {
            m_trashBar->hide();
        }
        m_currentDir = QDir(dirPath).absolutePath();
        const QModelIndex idx = m_model->setRootPath(m_currentDir);
        m_treeView->setRootIndex(idx);
        m_gridView->setRootIndex(idx);
        m_pathEdit->setText(m_currentDir);
        rebuildBreadcrumbs();
        refreshEmptyState();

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
        QDir::Filters f = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot;
        if (m_showHidden) f |= QDir::Hidden;
        const int count = d.entryList(f).size();
        QStorageInfo storage(m_currentDir);
        QString freeTxt = QStringLiteral("Unknown");
        if (storage.isValid() && storage.isReady()) {
            freeTxt = QString::fromStdString(FileOpsModel::humanReadableSize(
                static_cast<std::uint64_t>(std::max<qint64>(0, storage.bytesAvailable()))));
        }
        m_statusLabel->setText(QStringLiteral("%1 item(s)  •  Free space: %2  •  %3")
            .arg(count).arg(freeTxt, m_currentDir));
    }

    void recordRecent(const QString& path) {
        const QString clean = QDir::cleanPath(path);
        m_recent.removeAll(clean);
        m_recent.prepend(clean);
        while (m_recent.size() > 30) {
            m_recent.removeLast();
        }
        (void)saveFilesState(m_starred, m_recent);
    }

    void updatePreview(const QString& path) {
        m_previewedPath = path;
        QFileInfo fi(path);
        if (!fi.exists()) {
            m_previewTitle->setText(QStringLiteral("Preview"));
            m_previewSubtitle->setText(QStringLiteral("Item is no longer available."));
            m_previewMeta->hide();
            m_previewOpenBtn->setEnabled(false);
            m_previewStack->setCurrentIndex(2);
            return;
        }
        const QString displayName = fi.fileName().isEmpty() ? fi.absoluteFilePath() : fi.fileName();
        const QString typeStr = friendlyTypeLabel(fi);
        const QString sizeStr = fi.isDir()
            ? QStringLiteral("%1 item(s)").arg(QDir(path).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size())
            : QString::fromStdString(FileOpsModel::humanReadableSize(static_cast<std::uint64_t>(std::max<qint64>(0, fi.size()))));

        m_previewTitle->setText(displayName);
        m_previewSubtitle->setText(typeStr + QStringLiteral("  •  ") + sizeStr);
        m_previewOpenBtn->setEnabled(true);
        m_previewOpenBtn->setText(fi.isDir() ? QStringLiteral("Open Folder") : QStringLiteral("Open File"));
        m_starBtn->setText(m_starred.contains(QDir::cleanPath(path)) ? QStringLiteral("Unstar") : QStringLiteral("Star"));

        m_previewMeta->setText(
            QStringLiteral("Size: %1\nModified: %2\nPermissions: %3\nOwner: %4")
                .arg(sizeStr,
                     fi.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                     formatPermissions(fi.permissions()),
                     fi.owner().isEmpty() ? QStringLiteral("—") : fi.owner()));
        m_previewMeta->show();

        if (fi.isDir()) {
            m_previewFallbackIcon->setPixmap(renderGlyphIcon(QStringLiteral("folder"), 48).pixmap(48, 48));
            m_previewFallbackTitle->setText(displayName);
            m_previewFallbackBody->setText(QStringLiteral("Folder containing %1.").arg(sizeStr));
            m_previewStack->setCurrentIndex(2);
            return;
        }

        const QString kind = classifyExtension(fi.suffix().toLower());
        if (kind == QStringLiteral("image") && fi.size() <= kMaxImagePreviewBytes) {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            const QImage img = reader.read();
            if (!img.isNull()) {
                const QSize box(std::max(180, m_previewImage->width() - 16), 240);
                const QPixmap scaled = QPixmap::fromImage(img).scaled(box, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                m_previewImage->setPixmap(scaled);
                m_previewSubtitle->setText(QStringLiteral("%1  •  %2×%3  •  %4")
                    .arg(typeStr).arg(img.width()).arg(img.height()).arg(sizeStr));
                m_previewStack->setCurrentIndex(0);
                return;
            }
        }

        if (kind == QStringLiteral("pdf")) {
            const QString pdftoppm = QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));
            if (!pdftoppm.isEmpty()) {
                // Private 0700 temp directory prevents /tmp symlink TOCTOU overwrite
                QTemporaryDir tmpDir;
                if (tmpDir.isValid()) {
                    const QString prefix = tmpDir.filePath(QStringLiteral("page1"));
                    QProcess proc;
                    proc.start(pdftoppm, {
                        QStringLiteral("-png"), QStringLiteral("-singlefile"),
                        QStringLiteral("-f"), QStringLiteral("1"),
                        QStringLiteral("-scale-to"), QStringLiteral("320"),
                        QStringLiteral("--"), path, prefix
                    });
                    const QString outPng = prefix + QStringLiteral(".png");
                    if (proc.waitForFinished(2500) && proc.exitStatus() == QProcess::NormalExit &&
                        proc.exitCode() == 0 && QFileInfo::exists(outPng) && !QFileInfo(outPng).isSymLink()) {
                        QImage img(outPng);
                        if (!img.isNull()) {
                            m_previewImage->setPixmap(QPixmap::fromImage(img).scaled(QSize(260, 260), Qt::KeepAspectRatio, Qt::SmoothTransformation));
                            m_previewStack->setCurrentIndex(0);
                            return;
                        }
                    }
                }
            }
            m_previewFallbackIcon->setPixmap(renderGlyphIcon(QStringLiteral("pdf"), 48).pixmap(48, 48));
            m_previewFallbackTitle->setText(QStringLiteral("PDF Document"));
            m_previewFallbackBody->setText(QStringLiteral("Inline PDF preview requires poppler-utils (pdftoppm). Click Open File to launch your viewer."));
            m_previewStack->setCurrentIndex(2);
            return;
        }

        if (kind == QStringLiteral("text") && fi.isReadable()) {
            QFile f(path);
            if (f.open(QIODevice::ReadOnly)) {
                const QByteArray raw = f.read(kMaxTextPreviewBytes);
                if (!looksBinary(raw)) {
                    m_previewText->setPlainText(QString::fromUtf8(raw));
                    if (fi.size() > kMaxTextPreviewBytes) {
                        m_previewTextNote->setText(QStringLiteral("Read-only preview — showing first 64 KiB of %1.").arg(sizeStr));
                    } else {
                        m_previewTextNote->setText(QStringLiteral("Read-only text preview (%1 line(s)).").arg(m_previewText->document()->blockCount()));
                    }
                    m_previewStack->setCurrentIndex(1);
                    return;
                }
            }
        }

        m_previewFallbackIcon->setPixmap(renderGlyphIcon(kind, 48).pixmap(48, 48));
        m_previewFallbackTitle->setText(QStringLiteral("Preview unavailable"));
        m_previewFallbackBody->setText(QStringLiteral("No inline preview is supported for %1 files. Click Open File to launch it with the default application.").arg(typeStr));
        m_previewStack->setCurrentIndex(2);
    }

    void activateIndex(const QModelIndex& idx) {
        if (!idx.isValid()) return;
        const QString path = m_model->filePath(idx);
        if (QFileInfo(path).isDir()) {
            navigateTo(path, true);
        } else {
            recordRecent(path);
            (void)QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        }
    }

    QStringList selectedPaths() const {
        if (m_virtualPlace != VirtualPlace::None || !m_searchEdit->text().trimmed().isEmpty()) {
            QStringList out;
            for (QListWidgetItem* item : m_searchView->selectedItems()) {
                out.append(item->data(Qt::UserRole).toString());
            }
            return out;
        }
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
            if (m_virtualPlace != VirtualPlace::None) showVirtualPlace(m_virtualPlace);
            else refreshEmptyState();
            return;
        }
        m_searchView->clear();
        const auto hits = FileOpsModel::search(m_currentDir.toStdString(), trimmed.toStdString(), m_showHidden, 200);
        for (const auto& h : hits) {
            const QFileInfo fi(QString::fromStdString(h.path));
            auto* item = new QListWidgetItem(
                m_iconProvider.icon(fi),
                QString::fromStdString(h.name) + QStringLiteral("  —  ") + QString::fromStdString(h.path),
                m_searchView);
            item->setData(Qt::UserRole, QString::fromStdString(h.path));
        }
        if (hits.empty()) {
            m_emptyTitle->setText(QStringLiteral("No matching files"));
            m_emptySubtitle->setText(QStringLiteral("No items matched \"%1\" in this folder.").arg(trimmed));
            m_viewStack->setCurrentWidget(m_emptyPage);
        } else {
            m_viewStack->setCurrentWidget(m_searchView);
        }
        m_statusLabel->setText(QStringLiteral("%1 search result(s) for '%2'").arg(hits.size()).arg(trimmed));
    }

    void showContextMenu(const QPoint& globalPos) {
        QMenu menu(this);
        if (m_virtualPlace == VirtualPlace::Trash) {
            menu.addAction(QStringLiteral("Restore Selected"), this, &GiriFilesWindow::actionRestoreTrash);
            menu.addAction(QStringLiteral("Restore All"), this, &GiriFilesWindow::actionRestoreAllTrash);
            menu.addSeparator();
            menu.addAction(QStringLiteral("Empty Trash"), this, &GiriFilesWindow::actionEmptyTrash);
            menu.addSeparator();
            menu.addAction(QStringLiteral("Refresh"), this, [this] {
                populateSidebar();
                showVirtualPlace(VirtualPlace::Trash);
            });
            menu.exec(globalPos);
            return;
        }
        const QStringList sel = selectedPaths();
        if (sel.size() == 1) {
            const QString target = sel.first();
            menu.addAction(QStringLiteral("Open"), this, [this, target] {
                if (QFileInfo(target).isDir()) navigateTo(target, true);
                else {
                    recordRecent(target);
                    (void)QDesktopServices::openUrl(QUrl::fromLocalFile(target));
                }
            });
            QMenu* openWith = menu.addMenu(QStringLiteral("Open With"));
            openWith->addAction(QStringLiteral("Default Application"), this, [this, target] {
                recordRecent(target);
                (void)QDesktopServices::openUrl(QUrl::fromLocalFile(target));
            });
            const auto addAppIfFound = [&](const QString& label, const QString& bin) {
                if (!QStandardPaths::findExecutable(bin).isEmpty()) {
                    openWith->addAction(label, this, [this, bin, target] {
                        recordRecent(target);
                        (void)QProcess::startDetached(bin, {target});
                    });
                }
            };
            addAppIfFound(QStringLiteral("Text Editor (Mousepad)"), QStringLiteral("mousepad"));
            addAppIfFound(QStringLiteral("Brave Browser"), QStringLiteral("brave-browser"));
            addAppIfFound(QStringLiteral("Image Viewer (Viewnior)"), QStringLiteral("viewnior"));
            addAppIfFound(QStringLiteral("Archive Manager (Xarchiver)"), QStringLiteral("xarchiver"));
            openWith->addSeparator();
            openWith->addAction(QStringLiteral("Other Application..."), this, [this, target] {
                bool ok = false;
                const QString cmd = QInputDialog::getText(
                    this, QStringLiteral("Open With"),
                    QStringLiteral("Application executable name (e.g. mousepad, vlc, libreoffice):"),
                    QLineEdit::Normal, QString(), &ok).trimmed();
                if (!ok || cmd.isEmpty() || cmd.contains(QLatin1Char(' ')) || cmd.contains(QLatin1Char('/'))) {
                    return;
                }
                const QString resolved = QStandardPaths::findExecutable(cmd);
                if (resolved.isEmpty()) {
                    QMessageBox::warning(this, QStringLiteral("Application Not Found"),
                                         QStringLiteral("Executable '%1' is not installed on PATH.").arg(cmd));
                    return;
                }
                recordRecent(target);
                (void)QProcess::startDetached(resolved, {target});
            });
            if (target.startsWith(QStringLiteral("/media/")) || target.startsWith(QStringLiteral("/run/media/"))) {
                menu.addAction(QStringLiteral("Safely Unmount / Eject Hint"), this, [this, target] {
                    const QString udisks = QStandardPaths::findExecutable(QStringLiteral("udisksctl"));
                    if (udisks.isEmpty()) {
                        m_statusLabel->setText(QStringLiteral("Install udisks2 for CLI eject, or unmount from system settings."));
                        return;
                    }
                    QMessageBox::information(this, QStringLiteral("Removable Media"),
                        QStringLiteral("To unmount safely, close open files under %1 and run:\nudisksctl unmount -b <device>").arg(target));
                });
            }
            const QString lowerT = target.toLower();
            if (lowerT.endsWith(QStringLiteral(".tar.gz")) || lowerT.endsWith(QStringLiteral(".tgz")) ||
                lowerT.endsWith(QStringLiteral(".tar.xz")) || lowerT.endsWith(QStringLiteral(".tar.bz2")) ||
                lowerT.endsWith(QStringLiteral(".tar"))) {
                menu.addAction(QStringLiteral("Extract Archive Here"), this, [this, target] {
                    const QString tarBin = QStandardPaths::findExecutable(QStringLiteral("tar"));
                    if (tarBin.isEmpty()) return;
                    const QString dest = QFileInfo(target).absolutePath();
                    const int rc = QProcess::execute(tarBin, {QStringLiteral("--no-same-owner"), QStringLiteral("--no-same-permissions"), QStringLiteral("-xf"), target, QStringLiteral("-C"), dest});
                    m_statusLabel->setText(rc == 0 ? QStringLiteral("Archive extracted cleanly.") : QStringLiteral("Archive extraction failed (exit %1).").arg(rc));
                });
            } else if (lowerT.endsWith(QStringLiteral(".zip"))) {
                menu.addAction(QStringLiteral("Extract ZIP Here"), this, [this, target] {
                    const QString unzipBin = QStandardPaths::findExecutable(QStringLiteral("unzip"));
                    if (unzipBin.isEmpty()) { m_statusLabel->setText(QStringLiteral("unzip not installed.")); return; }
                    const QString dest = QFileInfo(target).absolutePath();
                    const int rc = QProcess::execute(unzipBin, {QStringLiteral("-n"), QStringLiteral("--"), target, QStringLiteral("-d"), dest});
                    m_statusLabel->setText(rc == 0 ? QStringLiteral("ZIP extracted cleanly.") : QStringLiteral("ZIP extraction failed (exit %1).").arg(rc));
                });
            }
            menu.addAction(QStringLiteral("Compress to .tar.gz"), this, [this, target] {
                const QString tarBin = QStandardPaths::findExecutable(QStringLiteral("tar"));
                if (tarBin.isEmpty()) return;
                const QFileInfo fi(target);
                const QString out = fi.absolutePath() + QLatin1Char('/') + fi.fileName() + QStringLiteral(".tar.gz");
                const int rc = QProcess::execute(tarBin, {QStringLiteral("-czf"), out, QStringLiteral("-C"), fi.absolutePath(), QStringLiteral("--"), fi.fileName()});
                m_statusLabel->setText(rc == 0 ? QStringLiteral("Created %1").arg(QFileInfo(out).fileName()) : QStringLiteral("Compression failed (exit %1).").arg(rc));
            });
            menu.addSeparator();
        }
        menu.addAction(QStringLiteral("New Window"), this, [this] {
            (void)QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--dir"), m_currentDir});
        });
        menu.addAction(QStringLiteral("New Folder"), this, &GiriFilesWindow::actionNewFolder);
        menu.addAction(QStringLiteral("New File"), this, &GiriFilesWindow::actionNewFile);
        menu.addAction(QStringLiteral("Open Terminal Here"), this, [this] {
            const QString term = !QStandardPaths::findExecutable(QStringLiteral("kitty")).isEmpty()
                ? QStringLiteral("kitty")
                : QStandardPaths::findExecutable(QStringLiteral("x-terminal-emulator"));
            if (!term.isEmpty()) {
                (void)QProcess::startDetached(term, {}, m_currentDir);
            }
        });
        menu.addSeparator();
        menu.addAction(QStringLiteral("Select All"), this, &GiriFilesWindow::actionSelectAll);
        menu.addAction(QStringLiteral("Refresh"), this, [this] {
            populateSidebar();
            refreshEmptyState();
            updateStatus();
        });
        menu.addSeparator();
        menu.addAction(QStringLiteral("Rename"), this, &GiriFilesWindow::actionRename);
        menu.addAction(QStringLiteral("Copy"), this, [this] { actionClipboard(ClipMode::Copy); });
        menu.addAction(QStringLiteral("Cut"), this, [this] { actionClipboard(ClipMode::Cut); });
        QAction* pasteAct = menu.addAction(QStringLiteral("Paste"), this, &GiriFilesWindow::actionPaste);
        pasteAct->setEnabled(!m_clipPaths.isEmpty());
        menu.addSeparator();
        if (sel.size() == 1) {
            const bool isStarred = m_starred.contains(QDir::cleanPath(sel.first()));
            menu.addAction(isStarred ? QStringLiteral("Remove from Starred") : QStringLiteral("Add to Starred"),
                           this, &GiriFilesWindow::actionToggleStar);
        }
        menu.addAction(QStringLiteral("Move to Trash"), this, &GiriFilesWindow::actionDelete);
        menu.addAction(QStringLiteral("Properties"), this, &GiriFilesWindow::actionProperties);
        menu.exec(globalPos);
    }

    void actionSelectAll() {
        if (m_virtualPlace != VirtualPlace::None || !m_searchEdit->text().trimmed().isEmpty()) {
            m_searchView->selectAll();
            return;
        }
        if (m_gridMode) m_gridView->selectAll();
        else m_treeView->selectAll();
    }

    void actionToggleStar() {
        const QStringList sel = selectedPaths();
        const QString target = sel.isEmpty() ? m_previewedPath : sel.first();
        if (target.isEmpty() || !QFileInfo::exists(target)) return;
        const QString clean = QDir::cleanPath(target);
        if (m_starred.contains(clean)) {
            m_starred.removeAll(clean);
        } else {
            m_starred.append(clean);
        }
        (void)saveFilesState(m_starred, m_recent);
        populateSidebar();
        m_starBtn->setText(m_starred.contains(clean) ? QStringLiteral("Unstar") : QStringLiteral("Star"));
        if (m_virtualPlace == VirtualPlace::Starred) {
            showVirtualPlace(VirtualPlace::Starred);
        }
    }

    void actionNewFolder() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("New Folder"), QStringLiteral("Folder name:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        const auto res = FileOpsModel::createDirectory(m_currentDir.toStdString(), name.toStdString());
        if (!res.ok) {
            QMessageBox::warning(this, QStringLiteral("New Folder Failed"), QString::fromStdString(res.error));
        }
        refreshEmptyState();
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
        refreshEmptyState();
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
        refreshEmptyState();
        updateStatus();
    }

    void movePathsToTrashWithUi(const QStringList& sel) {
        if (sel.isEmpty()) return;
        const auto reply = QMessageBox::question(
            this,
            QStringLiteral("Move to Trash"),
            QStringLiteral("Move %1 selected item(s) to Trash?").arg(sel.size()),
            QMessageBox::Yes | QMessageBox::No);
        if (reply != QMessageBox::Yes) return;
        for (const QString& path : sel) {
            const auto res = FileOpsModel::moveToTrash(path.toStdString());
            if (!res.ok) {
                QMessageBox::warning(
                    this,
                    QStringLiteral("Move to Trash Failed"),
                    QString::fromStdString(res.error));
                break;
            }
        }
        populateSidebar();
        refreshEmptyState();
        updateStatus();
    }

    void actionDelete() {
        if (m_virtualPlace == VirtualPlace::Trash) {
            return;
        }
        movePathsToTrashWithUi(selectedPaths());
    }

    void actionRestoreTrash() {
        if (m_virtualPlace != VirtualPlace::Trash) return;
        for (QListWidgetItem* item : m_searchView->selectedItems()) {
            const QString id = item->data(Qt::UserRole + 2).toString();
            if (id.isEmpty()) continue;
            const auto res = FileOpsModel::restoreFromTrash(id.toStdString());
            if (!res.ok) {
                QMessageBox::warning(this, QStringLiteral("Restore Failed"), QString::fromStdString(res.error));
                break;
            }
        }
        populateSidebar();
        showVirtualPlace(VirtualPlace::Trash);
    }

    void actionRestoreAllTrash() {
        if (m_virtualPlace != VirtualPlace::Trash) return;
        for (const auto& e : FileOpsModel::listTrash()) {
            const auto res = FileOpsModel::restoreFromTrash(e.id);
            if (!res.ok) {
                QMessageBox::warning(this, QStringLiteral("Restore Failed"), QString::fromStdString(res.error));
                break;
            }
        }
        populateSidebar();
        showVirtualPlace(VirtualPlace::Trash);
    }

    void actionEmptyTrash() {
        const std::size_t n = FileOpsModel::trashItemCount();
        if (n == 0U) {
            QMessageBox::information(this, QStringLiteral("Trash"), QStringLiteral("Trash is already empty."));
            return;
        }
        const auto reply = QMessageBox::warning(
            this,
            QStringLiteral("Empty Trash Permanently"),
            QStringLiteral("Permanently delete %1 item(s) in Trash? This cannot be undone.").arg(n),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
        if (reply != QMessageBox::Yes) return;
        const auto res = FileOpsModel::emptyTrash();
        if (!res.ok) {
            QMessageBox::warning(this, QStringLiteral("Empty Trash Failed"), QString::fromStdString(res.error));
        }
        populateSidebar();
        if (m_virtualPlace == VirtualPlace::Trash) {
            showVirtualPlace(VirtualPlace::Trash);
        }
    }

    void actionProperties() {
        const QStringList sel = selectedPaths();
        const QString target = sel.isEmpty() ? m_currentDir : sel.first();
        QFileInfo fi(target);
        QString symInfo;
        if (fi.isSymLink()) {
            const QString tgt = fi.symLinkTarget();
            symInfo = tgt + (QFileInfo::exists(tgt) ? QString() : QStringLiteral(" [BROKEN]"));
        }

        QDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("Properties — %1").arg(fi.fileName().isEmpty() ? fi.absoluteFilePath() : fi.fileName()));
        dlg.setWindowIcon(giri::glass::GiriBranding::brandIcon());
        dlg.setMinimumWidth(420);
        auto* root = new QVBoxLayout(&dlg);
        auto* form = new QFormLayout;
        form->setSpacing(8);
        form->addRow(QStringLiteral("Name:"), new QLabel(fi.fileName().isEmpty() ? fi.absoluteFilePath() : fi.fileName()));
        auto* pathLbl = new QLabel(fi.absoluteFilePath());
        pathLbl->setWordWrap(true);
        form->addRow(QStringLiteral("Location:"), pathLbl);
        form->addRow(QStringLiteral("Type:"), new QLabel(friendlyTypeLabel(fi)));
        if (!symInfo.isEmpty()) {
            auto* symLbl = new QLabel(symInfo);
            symLbl->setWordWrap(true);
            form->addRow(QStringLiteral("Symlink Target:"), symLbl);
        }
        form->addRow(QStringLiteral("Size:"), new QLabel(QString::fromStdString(
            FileOpsModel::humanReadableSize(static_cast<std::uint64_t>(std::max<qint64>(0, fi.size()))))));
        form->addRow(QStringLiteral("Modified:"), new QLabel(fi.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
        form->addRow(QStringLiteral("Owner:"), new QLabel(fi.owner().isEmpty() ? QStringLiteral("—") : fi.owner()));
        form->addRow(QStringLiteral("Mode:"), new QLabel(formatPermissions(fi.permissions())));
        root->addLayout(form);

        auto* ownerR = new QCheckBox(QStringLiteral("Read"));
        auto* ownerW = new QCheckBox(QStringLiteral("Write"));
        auto* ownerX = new QCheckBox(QStringLiteral("Exec"));
        auto* grpR = new QCheckBox(QStringLiteral("Read"));
        auto* grpW = new QCheckBox(QStringLiteral("Write"));
        auto* grpX = new QCheckBox(QStringLiteral("Exec"));
        auto* othR = new QCheckBox(QStringLiteral("Read"));
        auto* othW = new QCheckBox(QStringLiteral("Write"));
        auto* othX = new QCheckBox(QStringLiteral("Exec"));

        const auto perms = fi.permissions();
        ownerR->setChecked(perms & QFileDevice::ReadOwner);
        ownerW->setChecked(perms & QFileDevice::WriteOwner);
        ownerX->setChecked(perms & QFileDevice::ExeOwner);
        grpR->setChecked(perms & QFileDevice::ReadGroup);
        grpW->setChecked(perms & QFileDevice::WriteGroup);
        grpX->setChecked(perms & QFileDevice::ExeGroup);
        othR->setChecked(perms & QFileDevice::ReadOther);
        othW->setChecked(perms & QFileDevice::WriteOther);
        othX->setChecked(perms & QFileDevice::ExeOther);

        auto* pForm = new QFormLayout;
        auto* oRow = new QHBoxLayout; oRow->addWidget(ownerR); oRow->addWidget(ownerW); oRow->addWidget(ownerX);
        auto* gRow = new QHBoxLayout; gRow->addWidget(grpR); gRow->addWidget(grpW); gRow->addWidget(grpX);
        auto* tRow = new QHBoxLayout; tRow->addWidget(othR); tRow->addWidget(othW); tRow->addWidget(othX);
        pForm->addRow(QStringLiteral("Owner:"), oRow);
        pForm->addRow(QStringLiteral("Group:"), gRow);
        pForm->addRow(QStringLiteral("Other:"), tRow);
        if (!fi.isSymLink()) {
            root->addWidget(new QLabel(QStringLiteral("Permissions:")));
            root->addLayout(pForm);
        }

        auto* bb = new QDialogButtonBox(fi.isSymLink()
            ? QDialogButtonBox::Close
            : (QDialogButtonBox::Apply | QDialogButtonBox::Close));
        if (auto* applyBtn = bb->button(QDialogButtonBox::Apply)) {
            connect(applyBtn, &QPushButton::clicked, &dlg, [&]() {
                QFileDevice::Permissions next;
                if (ownerR->isChecked()) next |= QFileDevice::ReadOwner;
                if (ownerW->isChecked()) next |= QFileDevice::WriteOwner;
                if (ownerX->isChecked()) next |= QFileDevice::ExeOwner;
                if (grpR->isChecked()) next |= QFileDevice::ReadGroup;
                if (grpW->isChecked()) next |= QFileDevice::WriteGroup;
                if (grpX->isChecked()) next |= QFileDevice::ExeGroup;
                if (othR->isChecked()) next |= QFileDevice::ReadOther;
                if (othW->isChecked()) next |= QFileDevice::WriteOther;
                if (othX->isChecked()) next |= QFileDevice::ExeOther;
                const bool ok = QFile::setPermissions(target, next);
                m_statusLabel->setText(ok
                    ? QStringLiteral("Permissions updated cleanly (%1).").arg(formatPermissions(next))
                    : QStringLiteral("Permission update denied (check file ownership)."));
                dlg.accept();
            });
        }
        connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        root->addWidget(bb);
        dlg.exec();
    }
};

} // namespace

int main(int argc, char** argv) {
    bool verify = false;
    bool gridMode = false;
    bool startTrash = false;
    QString startDir = QDir::homePath();
    QString selectPath;
    std::string previewOut;
    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--verify") verify = true;
        else if (arg == "--trash") startTrash = true;
        else if (arg == "--dir" && i + 1 < argc) startDir = QString::fromLocal8Bit(argv[++i]);
        else if (arg == "--view" && i + 1 < argc) gridMode = (std::string(argv[++i]) == "grid");
        else if (arg == "--select" && i + 1 < argc) selectPath = QString::fromLocal8Bit(argv[++i]);
        else if (arg == "--preview-frame" && i + 1 < argc) previewOut = argv[++i];
    }

    if (verify) {
        const QString tmpState = QDir::tempPath() + QStringLiteral("/giri-files-state-verify.json");
        QFile::remove(tmpState);
        const bool saved = saveFilesState({QStringLiteral("/tmp/a.txt")}, {QStringLiteral("/tmp/b.png")}, tmpState);
        QStringList st, rc;
        loadFilesState(st, rc, tmpState);
        QFile::remove(tmpState);
        const bool ok = FileOpsModel::isSafeEntryName("notes.txt") &&
                        !FileOpsModel::isSafeEntryName("../escape") &&
                        FileOpsModel::humanReadableSize(2048) == "2.00 KiB" &&
                        looksBinary(QByteArray("\x00\x01\x02", 3)) &&
                        !looksBinary(QByteArray("Hello Giri OS\n")) &&
                        saved && st.contains(QStringLiteral("/tmp/a.txt")) && rc.contains(QStringLiteral("/tmp/b.png"));
        if (!ok) {
            std::cerr << "GIRI_FILES_NATIVE_VERIFY_FAIL\n";
            return 1;
        }
        std::cout << "GIRI_FILES_NATIVE_OK\n";
        return 0;
    }

    QApplication app(argc, argv);
    GiriFilesWindow win(startDir, !previewOut.empty());
    if (gridMode) {
        win.setGridMode(true);
    }
    if (startTrash) {
        win.openTrashView();
    }
    if (!previewOut.empty()) {
        if (!selectPath.isEmpty()) {
            win.selectAndPreviewPath(selectPath);
        } else {
            win.ensurePreviewLoaded();
        }
        QImage img(win.size(), QImage::Format_ARGB32_Premultiplied);
        win.render(&img);
        if (!img.save(QString::fromStdString(previewOut))) {
            return 1;
        }
        std::cout << "GIRI_FILES_NATIVE_PREVIEW_OK " << previewOut << "\n";
        return 0;
    }
    win.show();
    const int rc = app.exec();
    giri::glass::GlassThemeManager::shutdown();
    return rc;
}
