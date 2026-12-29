#include "giriglass/GlassWindow.hpp"
#include "giriglass/GlassThemeManager.hpp"

#include <QApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScreen>
#include <QShowEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#ifdef GIRI_HAVE_XCB
#  include <xcb/xcb.h>
#endif

namespace giri::glass {

GlassWindow::GlassWindow(
    const QString& title,
    GlassLevel backingLevel,
    WindowChromeMode chromeMode,
    QWidget* parent
)
    : QWidget(parent),
      m_title(title),
      m_backingLevel(backingLevel),
      m_chromeMode(chromeMode) {
    setWindowTitle(m_title);

    // Only request WA_TranslucentBackground when compositor, depth-32 ARGB support,
    // frameless chrome, and active non-solid tier permit per-pixel alpha transparency.
    m_wantsTranslucentBg = computeDesiredTranslucent();

    if (m_chromeMode == WindowChromeMode::ClientGlassHeader) {
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    } else {
        setWindowFlags(Qt::Window);
    }

    setAttribute(Qt::WA_TranslucentBackground, m_wantsTranslucentBg);
    setMinimumSize(720, 520);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(1, 1, 1, 1);
    rootLayout->setSpacing(0);

    if (m_chromeMode == WindowChromeMode::ClientGlassHeader) {
        m_headerBar = new QWidget(this);
        m_headerBar->setFixedHeight(44);
        m_headerBar->installEventFilter(this);

        auto* headerLayout = new QHBoxLayout(m_headerBar);
        headerLayout->setContentsMargins(16, 6, 12, 6);
        headerLayout->setSpacing(8);

        m_titleLabel = new QLabel(m_title, m_headerBar);
        m_titleLabel->setFont(tokens::typography().sectionTitle);
        headerLayout->addWidget(m_titleLabel);

        m_tierBadge = new QLabel(m_headerBar);
        m_tierBadge->setFont(tokens::typography().caption);
        headerLayout->addWidget(m_tierBadge);
        headerLayout->addStretch(1);

        auto makeWinBtn = [this](const QString& symbol, const QString& objName) {
            auto* b = new QPushButton(symbol, m_headerBar);
            b->setObjectName(objName);
            b->setFixedSize(28, 28);
            b->setCursor(Qt::PointingHandCursor);
            return b;
        };

        m_minBtn = makeWinBtn(QStringLiteral("−"), QStringLiteral("giriWinMin"));
        m_maxBtn = makeWinBtn(QStringLiteral("□"), QStringLiteral("giriWinMax"));
        m_closeBtn = makeWinBtn(QStringLiteral("×"), QStringLiteral("giriWinClose"));

        connect(m_minBtn, &QPushButton::clicked, this, &QWidget::showMinimized);
        connect(m_maxBtn, &QPushButton::clicked, this, &GlassWindow::toggleMaximizeRestore);
        connect(m_closeBtn, &QPushButton::clicked, this, &QWidget::close);

        headerLayout->addWidget(m_minBtn);
        headerLayout->addWidget(m_maxBtn);
        headerLayout->addWidget(m_closeBtn);
        rootLayout->addWidget(m_headerBar);
    }

    m_contentHost = new QWidget(this);
    m_contentLayout = new QVBoxLayout(m_contentHost);
    m_contentLayout->setContentsMargins(14, 10, 14, 14);
    m_contentLayout->setSpacing(12);
    rootLayout->addWidget(m_contentHost, 1);

    connect(&GlassThemeManager::instance(), &GlassThemeManager::themeChanged,
            this, &GlassWindow::handleThemeChanged);
    updateChromeColors();
}

void GlassWindow::setWindowTitleText(const QString& title) {
    m_title = title;
    setWindowTitle(title);
    if (m_titleLabel) {
        m_titleLabel->setText(title);
    }
}

bool GlassWindow::computeDesiredTranslucent() const noexcept {
    if (!GlassThemeManager::hasInstance()) {
        return false;
    }
    const auto& mgr = GlassThemeManager::instance();
    return (m_chromeMode == WindowChromeMode::ClientGlassHeader) &&
           mgr.compositorActive() &&
           mgr.x11ScreenHasDepth32() &&
           (mgr.effectiveTier() != GlassRenderTier::SolidFallback) &&
           (m_backingLevel != GlassLevel::Level4_SolidContent);
}

void GlassWindow::setBackingLevel(GlassLevel level) {
    if (m_backingLevel == level) {
        return;
    }
    m_backingLevel = level;
    const bool argbChanged = updateWindowArgbState();
    updateChromeColors();
    syncCompositorProperties();
    if (argbChanged) {
        emit windowArgbStateChanged();
    }
    update();
}

QString GlassWindow::tierBadgeText() const {
    return m_tierBadge ? m_tierBadge->text() : QString();
}

bool GlassWindow::shouldRenderOpaqueFallback() const noexcept {
    if (!GlassThemeManager::hasInstance()) {
        return true;
    }
    const auto& mgr = GlassThemeManager::instance();
    return (!mgr.compositorActive()) ||
           (mgr.effectiveTier() == GlassRenderTier::SolidFallback) ||
           (!m_wantsTranslucentBg) ||
           (!m_verifiedWindowArgb) ||
           (m_backingLevel == GlassLevel::Level4_SolidContent);
}

QSize GlassWindow::recommendedWindowSize(const QSize& availableScreenSize) {
    const int availW = std::max(640, availableScreenSize.width());
    const int availH = std::max(480, availableScreenSize.height());

    if (availW <= 860 || availH <= 640) {
        return QSize(std::min(availW - 24, 776), std::min(availH - 40, 550));
    }
    if (availW <= 1100) {
        return QSize(920, 660);
    }
    if (availW <= 1400) {
        return QSize(1120, 680);
    }
    return QSize(1280, 780);
}

void GlassWindow::toggleMaximizeRestore() {
    if (isMaximized()) {
        showNormal();
    } else {
        showMaximized();
    }
}

void GlassWindow::handleThemeChanged() {
    const bool argbChanged = updateWindowArgbState();
    updateChromeColors();
    syncCompositorProperties();
    if (argbChanged) {
        emit windowArgbStateChanged();
    }
    update();
}

bool GlassWindow::updateWindowArgbState() {
    const bool prevWants = m_wantsTranslucentBg;
    const bool prevVerified = m_verifiedWindowArgb;
    const bool prevDeferred = m_visualChangeDeferred;
    const int prevDepth = m_actualX11Depth;
    const int prevAlpha = m_actualAlphaBits;

    m_wantsTranslucentBg = computeDesiredTranslucent();

    if (!testAttribute(Qt::WA_WState_Created)) {
        setAttribute(Qt::WA_TranslucentBackground, m_wantsTranslucentBg);
        m_verifiedWindowArgb = false;
        m_visualChangeDeferred = false;
        m_actualX11Depth = 0;
        m_actualAlphaBits = 0;
    } else {
        // Native X11 window visual/depth is fixed at creation time; re-probe actual window state.
        m_verifiedWindowArgb = GlassThemeManager::probeWindowArgbVisual(
            this, &m_actualX11Depth, &m_actualAlphaBits);

        // If user promoted to Full/Restrained Glass after native creation on a 24-bit opaque visual,
        // defer safely to opaque rendering rather than recreating the native X11 window mid-session.
        m_visualChangeDeferred = m_wantsTranslucentBg && !m_verifiedWindowArgb;
    }

    return (m_wantsTranslucentBg != prevWants) ||
           (m_verifiedWindowArgb != prevVerified) ||
           (m_visualChangeDeferred != prevDeferred) ||
           (m_actualX11Depth != prevDepth) ||
           (m_actualAlphaBits != prevAlpha);
}

void GlassWindow::updateChromeColors() {
    if (!GlassThemeManager::hasInstance()) {
        return;
    }
    const auto& mgr = GlassThemeManager::instance();
    const auto pal = mgr.currentPalette();
    if (m_titleLabel) {
        m_titleLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(pal.textPrimary.name()));
    }
    if (m_tierBadge) {
        QString tierStr;
        if (m_visualChangeDeferred) {
            tierStr = QStringLiteral("OPAQUE FALLBACK (REOPEN FOR GLASS)");
        } else if (shouldRenderOpaqueFallback()) {
            if (!mgr.compositorActive()) {
                tierStr = QStringLiteral("SOLID FALLBACK (NO COMPOSITOR)");
            } else if (!mgr.x11ScreenHasDepth32()) {
                tierStr = QStringLiteral("SOLID FALLBACK (NO ARGB)");
            } else {
                tierStr = QStringLiteral("SOLID FALLBACK");
            }
        } else if (mgr.effectiveTier() == GlassRenderTier::Restrained) {
            tierStr = QStringLiteral("RESTRAINED HD2000");
        } else {
            tierStr = QStringLiteral("FULL GLASS");
        }
        m_tierBadge->setText(tierStr);
        m_tierBadge->setStyleSheet(
            QStringLiteral(
                "color: %1; background: %2; border: 1px solid %3; "
                "border-radius: 7px; padding: 2px 8px; font-size: 10px; font-weight: 600;")
                .arg(pal.accentCyan.name(),
                     pal.secondarySurface.name(),
                     pal.accentBlue.name()));
    }
    if (m_closeBtn) {
        m_closeBtn->setStyleSheet(
            QStringLiteral("QPushButton { padding: 0px; border-radius: 7px; } "
                           "QPushButton:hover { background: %1; color: #FFFFFF; border-color: %1; }")
                .arg(pal.statusDanger.name()));
    }
    if (m_minBtn) {
        m_minBtn->setStyleSheet(QStringLiteral("QPushButton { padding: 0px; border-radius: 7px; }"));
    }
    if (m_maxBtn) {
        m_maxBtn->setStyleSheet(QStringLiteral("QPushButton { padding: 0px; border-radius: 7px; }"));
    }
}

void GlassWindow::syncCompositorProperties() {
#if defined(GIRI_HAVE_XCB) && QT_CONFIG(xcb)
    if (!qGuiApp || !testAttribute(Qt::WA_WState_Created)) {
        return;
    }
    auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11) {
        return;
    }
    xcb_connection_t* conn = x11->connection();
    if (!conn) {
        return;
    }

    auto setOrClearCardinal = [conn](xcb_window_t win, const char* atomName, bool enable) {
        xcb_intern_atom_cookie_t cookie =
            xcb_intern_atom(conn, 0, static_cast<uint16_t>(std::strlen(atomName)), atomName);
        xcb_intern_atom_reply_t* reply = xcb_intern_atom_reply(conn, cookie, nullptr);
        if (!reply) {
            return;
        }
        const xcb_atom_t atom = reply->atom;
        std::free(reply);
        if (enable) {
            const uint32_t one = 1U;
            xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win, atom,
                                XCB_ATOM_CARDINAL, 32, 1, &one);
        } else {
            xcb_delete_property(conn, win, atom);
        }
    };

    const xcb_window_t xwin = static_cast<xcb_window_t>(winId());
    const bool opaqueFallback = shouldRenderOpaqueFallback();
    const bool enableTranslucentBlur = !opaqueFallback;

    // 1. KDE/KWin compatibility hint (NOTE: Picom 9.1 does NOT read _KDE_NET_WM_BLUR_BEHIND_REGION).
    {
        const char* blurAtomName = "_KDE_NET_WM_BLUR_BEHIND_REGION";
        xcb_intern_atom_cookie_t cookie =
            xcb_intern_atom(conn, 0, static_cast<uint16_t>(std::strlen(blurAtomName)), blurAtomName);
        xcb_intern_atom_reply_t* reply = xcb_intern_atom_reply(conn, cookie, nullptr);
        if (reply) {
            const xcb_atom_t blurAtom = reply->atom;
            std::free(reply);
            if (enableTranslucentBlur) {
                xcb_change_property(conn, XCB_PROP_MODE_REPLACE, xwin, blurAtom,
                                    XCB_ATOM_CARDINAL, 32, 0, nullptr);
            } else {
                xcb_delete_property(conn, xwin, blurAtom);
            }
        }
    }

    // 2. Picom rule opt-out properties matched via picom.conf (`@:32c = 1`) for solid/decorated windows.
    //    Effective when configured in picom.conf at map time; picom ignores arbitrary X11 atoms without config rules.
    setOrClearCardinal(xwin, "_GIRI_GLASS_NO_BLUR", opaqueFallback);
    setOrClearCardinal(xwin, "_GIRI_GLASS_RECTANGULAR",
                       (m_chromeMode == WindowChromeMode::WMDecorated) || opaqueFallback);

    xcb_flush(conn);
#endif
}

void GlassWindow::syncX11Connection() const noexcept {
#if defined(GIRI_HAVE_XCB) && QT_CONFIG(xcb)
    if (!qGuiApp) {
        return;
    }
    if (auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>()) {
        if (xcb_connection_t* conn = x11->connection()) {
            xcb_flush(conn);
            std::free(xcb_get_input_focus_reply(conn, xcb_get_input_focus(conn), nullptr));
        }
    }
#endif
}

bool GlassWindow::shouldScheduleGlxPostMapSync() const noexcept {
    if (!GlassThemeManager::hasInstance()) {
        return false;
    }
    const auto& mgr = GlassThemeManager::instance();
    if (!mgr.compositorActive() || mgr.compositorBackend() != CompositorBackend::Glx) {
        return false;
    }
    if (!isWindow() || isMaximized() || isFullScreen()) {
        return false;
    }
    return true;
}

void GlassWindow::scheduleGlxPostMapSync() {
    if (!qGuiApp || !testAttribute(Qt::WA_WState_Created) || !shouldScheduleGlxPostMapSync()) {
        return;
    }
    const bool hasX11Native =
#if defined(GIRI_HAVE_XCB) && QT_CONFIG(xcb)
        (qGuiApp->nativeInterface<QNativeInterface::QX11Application>() != nullptr);
#else
        false;
#endif
    const bool compositorOverride = GlassThemeManager::instance().hasManualCompositorOverride();
    if (!hasX11Native && !compositorOverride) {
        return;
    }
    const WId targetWin = winId();
    if (targetWin == 0 || m_glxSyncScheduled || m_glxSyncedWinId == targetWin) {
        return;
    }

    m_glxSyncScheduled = true;
    // Picom 9.1 GLX (--experimental-backends on Xvfb + Mesa llvmpipe) can bind an empty
    // pre-map XComposite pixmap for both translucent ARGB and 24-bit WM-decorated windows
    // until a post-map ConfigureNotify arrives. Queue a guarded one-shot 1 px resize nudge
    // and immediate restore whenever an active compositor is present.
    QTimer::singleShot(45, this, [this, targetWin]() {
        if (!testAttribute(Qt::WA_WState_Created) || !isVisible() || winId() != targetWin ||
            m_glxSyncedWinId == targetWin || !shouldScheduleGlxPostMapSync()) {
            m_glxSyncScheduled = false;
            return;
        }

        const QSize origSize = size();
        int nudgedWidth = origSize.width();
        if (origSize.width() < maximumWidth()) {
            nudgedWidth = origSize.width() + 1;
        } else if (origSize.width() > minimumWidth()) {
            nudgedWidth = origSize.width() - 1;
        } else {
            m_glxSyncedWinId = targetWin;
            m_glxSyncScheduled = false;
            return;
        }

        const QSize nudgedSize(nudgedWidth, origSize.height());
        m_glxSyncedWinId = targetWin;
        ++m_glxSyncCount;
        resize(nudgedSize);
        update();
        syncX11Connection();

        QTimer::singleShot(45, this, [this, targetWin, origSize, nudgedSize]() {
            m_glxSyncScheduled = false;
            if (!testAttribute(Qt::WA_WState_Created) || winId() != targetWin) {
                return;
            }
            if (size() == nudgedSize && !isMaximized() && !isFullScreen()) {
                resize(origSize);
                update();
                syncX11Connection();
            }
        });
    });
}

void GlassWindow::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event && event->type() == QEvent::WinIdChange && !testAttribute(Qt::WA_WState_Created)) {
        m_glxSyncedWinId = 0;
        m_glxSyncScheduled = false;
    }
}

void GlassWindow::showEvent(QShowEvent* event) {
    // Sync Picom opt-out atoms prior to map notification when the native window exists.
    if (testAttribute(Qt::WA_WState_Created)) {
        syncCompositorProperties();
    }
    QWidget::showEvent(event);
    const bool argbChanged = updateWindowArgbState();
    updateChromeColors();
    syncCompositorProperties();
    if (argbChanged) {
        emit windowArgbStateChanged();
    }

    if (!m_firstShowDone) {
        m_firstShowDone = true;
        const int durationMs = GlassThemeManager::hasInstance()
                                   ? GlassThemeManager::instance().transitionMs()
                                   : 0;
        if (durationMs > 0 && !shouldRenderOpaqueFallback()) {
            setWindowOpacity(0.90);
            auto* anim = new QPropertyAnimation(this, "windowOpacity", this);
            anim->setDuration(durationMs);
            anim->setStartValue(0.90);
            anim->setEndValue(1.0);
            anim->start(QAbstractAnimation::DeleteWhenStopped);
        } else {
            setWindowOpacity(1.0);
        }
    }

    if (!event || !event->spontaneous()) {
        scheduleGlxPostMapSync();
    }
}

void GlassWindow::mousePressEvent(QMouseEvent* event) {
    QWidget::mousePressEvent(event);
}

bool GlassWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_headerBar) {
        if (event->type() == QEvent::MouseButtonDblClick) {
            toggleMaximizeRestore();
            return true;
        }
        if (event->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton && windowHandle()) {
                // Delegates drag directly to Openbox / EWMH _NET_WM_MOVERESIZE.
                windowHandle()->startSystemMove();
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void GlassWindow::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);

    if (!GlassThemeManager::hasInstance()) {
        return;
    }
    const auto& mgr = GlassThemeManager::instance();
    const auto tok = mgr.tokensFor(m_backingLevel);
    const auto pal = mgr.currentPalette();
    const bool useSolidOpaque = shouldRenderOpaqueFallback();

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const bool roundedTranslucent = !useSolidOpaque &&
                                    (m_chromeMode == WindowChromeMode::ClientGlassHeader) &&
                                    !isMaximized();
    if (useSolidOpaque) {
        // Unconditionally fill full client rect opaque so uncomposited X11 never shows black corners.
        painter.fillRect(rect(), pal.midnightCanvas);
        if (m_chromeMode == WindowChromeMode::ClientGlassHeader && !isMaximized()) {
            painter.setRenderHint(QPainter::Antialiasing, false);
            painter.setPen(QPen(tok.border, 1.0));
            painter.drawRect(rect().adjusted(0, 0, -1, -1));
        }
    } else {
        const qreal radius = roundedTranslucent ? static_cast<qreal>(tok.cornerRadiusPx) : 0.0;
        const QRectF bounds = roundedTranslucent ? QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5) : QRectF(rect());

        QPainterPath path;
        path.addRoundedRect(bounds, radius, radius);
        painter.fillPath(path, tok.fill);

        painter.save();
        painter.setClipPath(path);
        const QRectF inner = bounds.adjusted(1.0, 1.0, -1.0, -1.0);
        painter.setPen(QPen(tok.specularTop, 1.0));
        painter.drawRoundedRect(inner, std::max(0.0, radius - 1.0), std::max(0.0, radius - 1.0));
        painter.restore();

        if (roundedTranslucent) {
            painter.setPen(QPen(tok.border, 1.0));
            painter.drawPath(path);
        }
    }

    // Draw crisp header divider below window chrome.
    if (m_headerBar) {
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.setPen(QPen(tok.border, 1.0));
        const int y = m_headerBar->geometry().bottom();
        painter.drawLine(12, y, width() - 12, y);
    }
}

}  // namespace giri::glass
