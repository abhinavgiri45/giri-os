#pragma once

#include "giriglass/GlassTokens.hpp"

#include <QWidget>

class QLabel;
class QPushButton;
class QVBoxLayout;

namespace giri::glass {

enum class WindowChromeMode {
    WMDecorated = 0,
    ClientGlassHeader = 1
};

class GlassWindow : public QWidget {
    Q_OBJECT

public:
    explicit GlassWindow(
        const QString& title,
        GlassLevel backingLevel = GlassLevel::Level2_Standard,
        WindowChromeMode chromeMode = WindowChromeMode::ClientGlassHeader,
        QWidget* parent = nullptr
    );

    QWidget* contentContainer() const noexcept { return m_contentHost; }
    QVBoxLayout* contentLayout() const noexcept { return m_contentLayout; }

    void setWindowTitleText(const QString& title);
    void setBackingLevel(GlassLevel level);

    bool windowHasRealArgbVisual() const noexcept { return m_verifiedWindowArgb; }
    int actualX11Depth() const noexcept { return m_actualX11Depth; }
    int actualAlphaBits() const noexcept { return m_actualAlphaBits; }
    bool wantsTranslucentSurface() const noexcept { return m_wantsTranslucentBg; }
    bool isGlassVisualDeferred() const noexcept { return m_visualChangeDeferred; }
    bool shouldRenderOpaqueFallback() const noexcept;
    bool shouldScheduleGlxPostMapSync() const noexcept;
    bool isGlxPostMapSyncPending() const noexcept { return m_glxSyncScheduled; }
    int glxPostMapSyncCount() const noexcept { return m_glxSyncCount; }
    QString tierBadgeText() const;

    // Responsive minimum/recommended sizing verified for 800x600 .. 1920x1080 screens.
    static QSize recommendedWindowSize(const QSize& availableScreenSize);

signals:
    void windowArgbStateChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void handleThemeChanged();
    void toggleMaximizeRestore();

private:
    bool computeDesiredTranslucent() const noexcept;
    void syncCompositorProperties();
    void syncX11Connection() const noexcept;
    void scheduleGlxPostMapSync();
    bool updateWindowArgbState();
    void updateChromeColors();

    QString m_title;
    GlassLevel m_backingLevel;
    WindowChromeMode m_chromeMode;
    QWidget* m_headerBar{nullptr};
    QLabel* m_titleLabel{nullptr};
    QLabel* m_tierBadge{nullptr};
    QPushButton* m_minBtn{nullptr};
    QPushButton* m_maxBtn{nullptr};
    QPushButton* m_closeBtn{nullptr};
    QWidget* m_contentHost{nullptr};
    QVBoxLayout* m_contentLayout{nullptr};
    bool m_firstShowDone{false};
    bool m_wantsTranslucentBg{false};
    bool m_verifiedWindowArgb{false};
    bool m_visualChangeDeferred{false};
    int m_actualX11Depth{0};
    int m_actualAlphaBits{0};
    WId m_glxSyncedWinId{0};
    bool m_glxSyncScheduled{false};
    int m_glxSyncCount{0};
};

}  // namespace giri::glass
