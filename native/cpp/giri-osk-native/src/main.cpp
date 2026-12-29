/*
 * Giri OS — Native C++20 / Qt6 On-Screen Keyboard & Screen Magnifier
 *
 * Security & Accessibility Contract:
 * - Zero focus stealing (Qt::WindowDoesNotAcceptFocus) so input lands in the
 *   active application or greeter password field.
 * - Zero keystroke or credential logging (never writes typed keys to stdout,
 *   stderr, files, or IPC).
 * - Uses X11 XTest directly when built with libXtst, falling back cleanly to
 *   safe argv `xdotool` (no shell) if unavailable.
 * - Includes `--magnifier` live X11 screen-zoom lens for visual accessibility.
 */

#include <QApplication>
#include <QComboBox>
#include <QCursor>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "girishell/AccessibilityConfig.hpp"
#include "girishell/ConfigStore.hpp"

#ifdef GIRI_OSK_HAVE_X11
#  include <X11/Xatom.h>
#  include <X11/Xlib.h>
#  include <X11/keysym.h>
#  ifdef GIRI_OSK_HAVE_XTEST
#    include <X11/extensions/XTest.h>
#  endif
#endif

namespace {

void applyFloatingWindowHints(QWidget& w, bool dockLike) {
#ifdef GIRI_OSK_HAVE_X11
    Display* dpy = XOpenDisplay(nullptr);
    if (!dpy) return;
    const Window xid = static_cast<Window>(w.winId());
    const Atom wmType = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
    const Atom typeVal = XInternAtom(dpy, dockLike ? "_NET_WM_WINDOW_TYPE_DOCK" : "_NET_WM_WINDOW_TYPE_UTILITY", False);
    XChangeProperty(dpy, xid, wmType, XA_ATOM, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(&typeVal), 1);
    const Atom wmState = XInternAtom(dpy, "_NET_WM_STATE", False);
    Atom states[2] = {
        XInternAtom(dpy, "_NET_WM_STATE_ABOVE", False),
        XInternAtom(dpy, "_NET_WM_STATE_SKIP_TASKBAR", False)
    };
    XChangeProperty(dpy, xid, wmState, XA_ATOM, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(states), 2);
    XFlush(dpy);
    XCloseDisplay(dpy);
#else
    (void)w;
    (void)dockLike;
#endif
}

struct KeySpec {
    const char* label;
    const char* shiftLabel;
    const char* xsym;
    const char* shiftXsym;
    int colSpan;
    bool modifier;
};

void injectKeySym(const char* keysymName, bool shift, bool ctrl, bool alt) {
    if (!keysymName || keysymName[0] == '\0') return;
#ifdef GIRI_OSK_HAVE_XTEST
    Display* dpy = XOpenDisplay(nullptr);
    if (dpy) {
        const KeySym ks = XStringToKeysym(keysymName);
        if (ks != NoSymbol) {
            const KeyCode kc = XKeysymToKeycode(dpy, ks);
            if (kc != 0) {
                const KeyCode kcShift = XKeysymToKeycode(dpy, XK_Shift_L);
                const KeyCode kcCtrl = XKeysymToKeycode(dpy, XK_Control_L);
                const KeyCode kcAlt = XKeysymToKeycode(dpy, XK_Alt_L);
                if (ctrl && kcCtrl) XTestFakeKeyEvent(dpy, kcCtrl, True, CurrentTime);
                if (alt && kcAlt) XTestFakeKeyEvent(dpy, kcAlt, True, CurrentTime);
                if (shift && kcShift) XTestFakeKeyEvent(dpy, kcShift, True, CurrentTime);
                XTestFakeKeyEvent(dpy, kc, True, CurrentTime);
                XTestFakeKeyEvent(dpy, kc, False, CurrentTime);
                if (shift && kcShift) XTestFakeKeyEvent(dpy, kcShift, False, CurrentTime);
                if (alt && kcAlt) XTestFakeKeyEvent(dpy, kcAlt, False, CurrentTime);
                if (ctrl && kcCtrl) XTestFakeKeyEvent(dpy, kcCtrl, False, CurrentTime);
                XFlush(dpy);
                XCloseDisplay(dpy);
                return;
            }
        }
        XCloseDisplay(dpy);
    }
#endif
    const QString xdo = QStandardPaths::findExecutable(QStringLiteral("xdotool"));
    if (xdo.isEmpty()) return;
    QString combo;
    if (ctrl) combo += QStringLiteral("ctrl+");
    if (alt) combo += QStringLiteral("alt+");
    if (shift) combo += QStringLiteral("shift+");
    combo += QString::fromLatin1(keysymName);
    (void)QProcess::startDetached(xdo, {QStringLiteral("key"), QStringLiteral("--clearmodifiers"), combo});
}

class DragHeader final : public QWidget {
public:
    explicit DragHeader(QWidget* target, QWidget* parent = nullptr)
        : QWidget(parent), m_target(target) {
        setCursor(Qt::SizeAllCursor);
    }

protected:
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton && m_target) {
            m_dragging = true;
            m_offset = e->globalPosition().toPoint() - m_target->frameGeometry().topLeft();
            e->accept();
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_dragging && m_target) {
            m_target->move(e->globalPosition().toPoint() - m_offset);
            e->accept();
        }
    }
    void mouseReleaseEvent(QMouseEvent*) override {
        m_dragging = false;
    }

private:
    QWidget* m_target{nullptr};
    bool m_dragging{false};
    QPoint m_offset;
};

class GiriOskWindow final : public QWidget {
public:
    GiriOskWindow(const QString& initialLayout, bool highContrast, bool lightMode, bool verify)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus)
        , m_layoutId(initialLayout)
        , m_highContrast(highContrast)
        , m_lightMode(lightMode) {
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setFocusPolicy(Qt::NoFocus);
        setWindowTitle(QStringLiteral("Giri On-Screen Keyboard"));
        setAccessibleName(QStringLiteral("Giri On-Screen Keyboard"));
        setAccessibleDescription(QStringLiteral("Accessible touch and pointer keyboard for Giri OS"));

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(10, 8, 10, 10);
        root->setSpacing(6);

        auto* hdr = new DragHeader(this, this);
        auto* hLay = new QHBoxLayout(hdr);
        hLay->setContentsMargins(4, 2, 4, 2);
        hLay->setSpacing(6);

        auto* title = new QLabel(QStringLiteral("Giri Keyboard"), hdr);
        title->setObjectName(QStringLiteral("OskTitle"));
        title->setFocusPolicy(Qt::NoFocus);

        m_layoutBox = new QComboBox(hdr);
        m_layoutBox->setFocusPolicy(Qt::NoFocus);
        m_layoutBox->setAccessibleName(QStringLiteral("Keyboard layout"));
        m_layoutBox->addItem(QStringLiteral("EN-US (QWERTY)"), QStringLiteral("en"));
        m_layoutBox->addItem(QStringLiteral("FR (AZERTY)"), QStringLiteral("fr"));
        m_layoutBox->addItem(QStringLiteral("Symbols & Numbers"), QStringLiteral("sym"));
        const int idx = std::max(0, m_layoutBox->findData(m_layoutId));
        m_layoutBox->setCurrentIndex(idx);
        connect(m_layoutBox, &QComboBox::currentIndexChanged, this, [this](int) {
            m_layoutId = m_layoutBox->currentData().toString();
            rebuildKeys();
        });

        m_sizeBox = new QComboBox(hdr);
        m_sizeBox->setFocusPolicy(Qt::NoFocus);
        m_sizeBox->setAccessibleName(QStringLiteral("Keyboard size"));
        m_sizeBox->addItem(QStringLiteral("Compact"), 0);
        m_sizeBox->addItem(QStringLiteral("Standard"), 1);
        m_sizeBox->addItem(QStringLiteral("Large"), 2);
        m_sizeBox->setCurrentIndex(1);
        connect(m_sizeBox, &QComboBox::currentIndexChanged, this, [this](int i) {
            applySizePreset(i);
        });

        auto* hcBtn = new QPushButton(QStringLiteral("HC"), hdr);
        hcBtn->setFocusPolicy(Qt::NoFocus);
        hcBtn->setCheckable(true);
        hcBtn->setChecked(m_highContrast);
        hcBtn->setAccessibleName(QStringLiteral("Toggle high contrast keyboard"));
        connect(hcBtn, &QPushButton::toggled, this, [this](bool on) {
            m_highContrast = on;
            applyStyle();
        });

        auto* closeBtn = new QPushButton(QStringLiteral("Close"), hdr);
        closeBtn->setFocusPolicy(Qt::NoFocus);
        closeBtn->setAccessibleName(QStringLiteral("Close on-screen keyboard"));
        connect(closeBtn, &QPushButton::clicked, this, []() { QApplication::quit(); });

        hLay->addWidget(title);
        hLay->addStretch(1);
        hLay->addWidget(m_layoutBox);
        hLay->addWidget(m_sizeBox);
        hLay->addWidget(hcBtn);
        hLay->addWidget(closeBtn);
        root->addWidget(hdr);

        m_gridWrap = new QWidget(this);
        m_gridWrap->setFocusPolicy(Qt::NoFocus);
        m_grid = new QGridLayout(m_gridWrap);
        m_grid->setContentsMargins(0, 0, 0, 0);
        m_grid->setSpacing(5);
        root->addWidget(m_gridWrap, 1);

        applyStyle();
        applySizePreset(1);
        rebuildKeys();

        if (!verify) {
            positionBottomCenter();
        }
    }

    int keyCount() const { return static_cast<int>(m_keyButtons.size()); }

protected:
    void showEvent(QShowEvent* e) override {
        QWidget::showEvent(e);
        applyFloatingWindowHints(*this, false);
    }

private:
    void positionBottomCenter() {
        if (QScreen* scr = QGuiApplication::primaryScreen()) {
            const QRect g = scr->availableGeometry();
            move(g.x() + (g.width() - width()) / 2, g.y() + g.height() - height() - 74);
        }
    }

    void applySizePreset(int preset) {
        if (preset == 0) resize(680, 220);
        else if (preset == 2) resize(1020, 320);
        else resize(840, 268);
        positionBottomCenter();
    }

    void applyStyle() {
        if (m_highContrast) {
            setStyleSheet(QStringLiteral(
                "QWidget { background: #000000; color: #FFFFFF; font-family: Inter, sans-serif; }"
                "QLabel#OskTitle { font-size: 13px; font-weight: 700; color: #FFFF00; }"
                "QPushButton { background: #000000; color: #FFFFFF; border: 2px solid #FFFFFF; border-radius: 6px; font-size: 14px; font-weight: 700; min-height: 32px; padding: 2px 6px; }"
                "QPushButton:hover { background: #FFFF00; color: #000000; }"
                "QPushButton:checked { background: #00FFFF; color: #000000; }"
                "QComboBox { background: #000000; color: #FFFFFF; border: 2px solid #FFFFFF; padding: 3px 8px; }"));
        } else if (m_lightMode) {
            setStyleSheet(QStringLiteral(
                "QWidget { background: #F1F5FB; color: #0F172A; font-family: Inter, sans-serif; }"
                "QLabel#OskTitle { font-size: 12px; font-weight: 700; color: #0284C7; }"
                "QPushButton { background: #FFFFFF; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 7px; font-size: 13px; font-weight: 600; min-height: 32px; padding: 2px 6px; }"
                "QPushButton:hover { background: #E0F2FE; border-color: #0284C7; }"
                "QPushButton:checked { background: #2563EB; color: #FFFFFF; border-color: #2563EB; }"
                "QComboBox { background: #FFFFFF; color: #0F172A; border: 1px solid #CBD5E1; border-radius: 6px; padding: 3px 8px; }"));
        } else {
            setStyleSheet(QStringLiteral(
                "QWidget { background: #0A1122; color: #F1F5F9; font-family: Inter, sans-serif; }"
                "QLabel#OskTitle { font-size: 12px; font-weight: 700; color: #38BDF8; }"
                "QPushButton { background: #142038; color: #F1F5F9; border: 1px solid #263B63; border-radius: 7px; font-size: 13px; font-weight: 600; min-height: 32px; padding: 2px 6px; }"
                "QPushButton:hover { background: #1E3256; border-color: #38BDF8; }"
                "QPushButton:checked { background: #2563EB; color: #FFFFFF; border-color: #38BDF8; }"
                "QComboBox { background: #142038; color: #F1F5F9; border: 1px solid #263B63; border-radius: 6px; padding: 3px 8px; }"));
        }
    }

    static std::vector<std::vector<KeySpec>> rowsForLayout(const QString& id) {
        if (id == QStringLiteral("fr")) {
            return {
                {{"1","&","1","ampersand",1,false},{"2","é","2","eacute",1,false},{"3","\"","3","quotedbl",1,false},{"4","'","4","apostrophe",1,false},{"5","(","5","parenleft",1,false},{"6","-","6","minus",1,false},{"7","è","7","egrave",1,false},{"8","_","8","underscore",1,false},{"9","ç","9","ccedilla",1,false},{"0","à","0","agrave",1,false},{"Bksp","Bksp","BackSpace","BackSpace",2,false}},
                {{"Tab","Tab","Tab","Tab",2,false},{"a","A","a","A",1,false},{"z","Z","z","Z",1,false},{"e","E","e","E",1,false},{"r","R","r","R",1,false},{"t","T","t","T",1,false},{"y","Y","y","Y",1,false},{"u","U","u","U",1,false},{"i","I","i","I",1,false},{"o","O","o","O",1,false},{"p","P","p","P",1,false}},
                {{"Caps","Caps","__CAPS__","__CAPS__",2,true},{"q","Q","q","Q",1,false},{"s","S","s","S",1,false},{"d","D","d","D",1,false},{"f","F","f","F",1,false},{"g","G","g","G",1,false},{"h","H","h","H",1,false},{"j","J","j","J",1,false},{"k","K","k","K",1,false},{"l","L","l","L",1,false},{"m","M","m","M",1,false},{"Enter","Enter","Return","Return",2,false}},
                {{"Shift","Shift","__SHIFT__","__SHIFT__",2,true},{"w","W","w","W",1,false},{"x","X","x","X",1,false},{"c","C","c","C",1,false},{"v","V","v","V",1,false},{"b","B","b","B",1,false},{"n","N","n","N",1,false},{",","?","comma","question",1,false},{";",".","semicolon","period",1,false},{":","/","colon","slash",1,false},{"Shift","Shift","__SHIFT__","__SHIFT__",2,true}},
                {{"Esc","Esc","Escape","Escape",1,false},{"Ctrl","Ctrl","__CTRL__","__CTRL__",1,true},{"Alt","Alt","__ALT__","__ALT__",1,true},{"Space","Space","space","space",5,false},{"←","←","Left","Left",1,false},{"↑","↑","Up","Up",1,false},{"↓","↓","Down","Down",1,false},{"→","→","Right","Right",1,false}}
            };
        }
        if (id == QStringLiteral("sym")) {
            return {
                {{"1","1","1","1",1,false},{"2","2","2","2",1,false},{"3","3","3","3",1,false},{"4","4","4","4",1,false},{"5","5","5","5",1,false},{"6","6","6","6",1,false},{"7","7","7","7",1,false},{"8","8","8","8",1,false},{"9","9","9","9",1,false},{"0","0","0","0",1,false},{"Bksp","Bksp","BackSpace","BackSpace",2,false}},
                {{"!","!","exclam","exclam",1,false},{"@","@","at","at",1,false},{"#","#","numbersign","numbersign",1,false},{"$","$","dollar","dollar",1,false},{"%","%","percent","percent",1,false},{"^","^","asciicircum","asciicircum",1,false},{"&","&","ampersand","ampersand",1,false},{"*","*","asterisk","asterisk",1,false},{"(","(","parenleft","parenleft",1,false},{")",")","parenright","parenright",1,false},{"-","-","minus","minus",1,false},{"=","=","equal","equal",1,false}},
                {{"[","[","bracketleft","bracketleft",1,false},{"]","]","bracketright","bracketright",1,false},{"{","{","braceleft","braceleft",1,false},{"}","}","braceright","braceright",1,false},{"\\","\\","backslash","backslash",1,false},{"|","|","bar","bar",1,false},{";",";","semicolon","semicolon",1,false},{":",":","colon","colon",1,false},{"'","'","apostrophe","apostrophe",1,false},{"\"","\"","quotedbl","quotedbl",1,false},{"Enter","Enter","Return","Return",2,false}},
                {{"_","_","underscore","underscore",1,false},{"+","+","plus","plus",1,false},{"~","~","asciitilde","asciitilde",1,false},{"`","`","grave","grave",1,false},{"<","<","less","less",1,false},{">",">","greater","greater",1,false},{",",",","comma","comma",1,false},{".",".","period","period",1,false},{"/","/","slash","slash",1,false},{"?","?","question","question",1,false},{"Tab","Tab","Tab","Tab",2,false}},
                {{"Esc","Esc","Escape","Escape",1,false},{"Ctrl","Ctrl","__CTRL__","__CTRL__",1,true},{"Alt","Alt","__ALT__","__ALT__",1,true},{"Space","Space","space","space",5,false},{"←","←","Left","Left",1,false},{"↑","↑","Up","Up",1,false},{"↓","↓","Down","Down",1,false},{"→","→","Right","Right",1,false}}
            };
        }
        return {
            {{"1","!","1","exclam",1,false},{"2","@","2","at",1,false},{"3","#","3","numbersign",1,false},{"4","$","4","dollar",1,false},{"5","%","5","percent",1,false},{"6","^","6","asciicircum",1,false},{"7","&","7","ampersand",1,false},{"8","*","8","asterisk",1,false},{"9","(","9","parenleft",1,false},{"0",")","0","parenright",1,false},{"Bksp","Bksp","BackSpace","BackSpace",2,false}},
            {{"Tab","Tab","Tab","Tab",2,false},{"q","Q","q","Q",1,false},{"w","W","w","W",1,false},{"e","E","e","E",1,false},{"r","R","r","R",1,false},{"t","T","t","T",1,false},{"y","Y","y","Y",1,false},{"u","U","u","U",1,false},{"i","I","i","I",1,false},{"o","O","o","O",1,false},{"p","P","p","P",1,false}},
            {{"Caps","Caps","__CAPS__","__CAPS__",2,true},{"a","A","a","A",1,false},{"s","S","s","S",1,false},{"d","D","d","D",1,false},{"f","F","f","F",1,false},{"g","G","g","G",1,false},{"h","H","h","H",1,false},{"j","J","j","J",1,false},{"k","K","k","K",1,false},{"l","L","l","L",1,false},{";",":","semicolon","colon",1,false},{"Enter","Enter","Return","Return",2,false}},
            {{"Shift","Shift","__SHIFT__","__SHIFT__",2,true},{"z","Z","z","Z",1,false},{"x","X","x","X",1,false},{"c","C","c","C",1,false},{"v","V","v","V",1,false},{"b","B","b","B",1,false},{"n","N","n","N",1,false},{"m","M","m","M",1,false},{",","<","comma","less",1,false},{".",">","period","greater",1,false},{"/","?","slash","question",1,false}},
            {{"Esc","Esc","Escape","Escape",1,false},{"Ctrl","Ctrl","__CTRL__","__CTRL__",1,true},{"Alt","Alt","__ALT__","__ALT__",1,true},{"Space","Space","space","space",5,false},{"←","←","Left","Left",1,false},{"↑","↑","Up","Up",1,false},{"↓","↓","Down","Down",1,false},{"→","→","Right","Right",1,false}}
        };
    }

    void updateKeyLabels() {
        const bool upper = (m_shift != m_caps);
        for (const auto& kb : m_keyButtons) {
            if (!kb.btn) continue;
            if (kb.spec.modifier) {
                const QString id = QString::fromLatin1(kb.spec.xsym);
                if (id == QStringLiteral("__SHIFT__")) kb.btn->setChecked(m_shift);
                else if (id == QStringLiteral("__CAPS__")) kb.btn->setChecked(m_caps);
                else if (id == QStringLiteral("__CTRL__")) kb.btn->setChecked(m_ctrl);
                else if (id == QStringLiteral("__ALT__")) kb.btn->setChecked(m_alt);
            } else {
                kb.btn->setText(QString::fromUtf8(upper ? kb.spec.shiftLabel : kb.spec.label));
            }
        }
    }

    void rebuildKeys() {
        for (const auto& kb : m_keyButtons) {
            if (kb.btn) {
                m_grid->removeWidget(kb.btn);
                delete kb.btn;
            }
        }
        m_keyButtons.clear();

        const auto rows = rowsForLayout(m_layoutId);
        for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
            int col = 0;
            for (const auto& spec : rows[static_cast<std::size_t>(r)]) {
                auto* btn = new QPushButton(QString::fromUtf8(spec.label), m_gridWrap);
                btn->setFocusPolicy(Qt::NoFocus);
                btn->setAccessibleName(QStringLiteral("Key %1").arg(QString::fromUtf8(spec.label)));
                if (spec.modifier) {
                    btn->setCheckable(true);
                }
                connect(btn, &QPushButton::clicked, this, [this, spec]() {
                    const QString sym = QString::fromLatin1(spec.xsym);
                    if (sym == QStringLiteral("__SHIFT__")) {
                        m_shift = !m_shift;
                        updateKeyLabels();
                        return;
                    }
                    if (sym == QStringLiteral("__CAPS__")) {
                        m_caps = !m_caps;
                        updateKeyLabels();
                        return;
                    }
                    if (sym == QStringLiteral("__CTRL__")) {
                        m_ctrl = !m_ctrl;
                        updateKeyLabels();
                        return;
                    }
                    if (sym == QStringLiteral("__ALT__")) {
                        m_alt = !m_alt;
                        updateKeyLabels();
                        return;
                    }
                    const bool upper = (m_shift != m_caps);
                    const bool useShiftSym = upper && (std::string(spec.shiftXsym) != spec.xsym);
                    injectKeySym(useShiftSym ? spec.shiftXsym : spec.xsym, false, m_ctrl, m_alt);
                    m_shift = false;
                    m_ctrl = false;
                    m_alt = false;
                    updateKeyLabels();
                });
                m_grid->addWidget(btn, r, col, 1, spec.colSpan);
                m_keyButtons.push_back({btn, spec});
                col += spec.colSpan;
            }
        }
        updateKeyLabels();
    }

    struct KeyBinding {
        QPushButton* btn{nullptr};
        KeySpec spec{};
    };

    QString m_layoutId;
    bool m_highContrast{false};
    bool m_lightMode{false};
    bool m_shift{false};
    bool m_caps{false};
    bool m_ctrl{false};
    bool m_alt{false};
    QComboBox* m_layoutBox{nullptr};
    QComboBox* m_sizeBox{nullptr};
    QWidget* m_gridWrap{nullptr};
    QGridLayout* m_grid{nullptr};
    std::vector<KeyBinding> m_keyButtons;
};

class GiriMagnifierWindow final : public QWidget {
public:
    explicit GiriMagnifierWindow(int zoomPct, bool verify)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus)
        , m_zoom(std::clamp(static_cast<double>(zoomPct) / 100.0, 1.5, 4.0)) {
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setFocusPolicy(Qt::NoFocus);
        setWindowTitle(QStringLiteral("Giri Magnifier"));
        setAccessibleName(QStringLiteral("Giri Screen Magnifier"));
        resize(360, 220);

        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(6, 4, 6, 6);
        lay->setSpacing(4);
        auto* hdr = new DragHeader(this, this);
        auto* hLay = new QHBoxLayout(hdr);
        hLay->setContentsMargins(4, 0, 0, 0);
        m_zoomLbl = new QLabel(QStringLiteral("Magnifier %1x").arg(m_zoom, 0, 'f', 1), hdr);
        m_zoomLbl->setStyleSheet(QStringLiteral("color: #38BDF8; font-weight: 700; font-size: 11px;"));
        auto* closeBtn = new QPushButton(QStringLiteral("×"), hdr);
        closeBtn->setFixedSize(22, 22);
        closeBtn->setFocusPolicy(Qt::NoFocus);
        closeBtn->setAccessibleName(QStringLiteral("Close screen magnifier"));
        connect(closeBtn, &QPushButton::clicked, this, []() { QApplication::quit(); });
        hLay->addWidget(m_zoomLbl);
        hLay->addStretch(1);
        hLay->addWidget(closeBtn);
        lay->addWidget(hdr);

        m_view = new QLabel(this);
        m_view->setMinimumSize(340, 180);
        m_view->setStyleSheet(QStringLiteral("background: #000000; border: 1px solid #38BDF8;"));
        lay->addWidget(m_view, 1);

        setStyleSheet(QStringLiteral("QWidget { background: #0A1122; border: 1px solid #38BDF8; }"));

        if (!verify) {
            if (QScreen* scr = QGuiApplication::primaryScreen()) {
                const QRect g = scr->availableGeometry();
                move(g.x() + g.width() - width() - 18, g.y() + 52);
            }
            connect(&m_timer, &QTimer::timeout, this, [this]() { captureFrame(); });
            m_timer.start(66);
        }
    }

protected:
    void showEvent(QShowEvent* e) override {
        QWidget::showEvent(e);
        applyFloatingWindowHints(*this, false);
    }

private:
    void captureFrame() {
        QScreen* scr = QGuiApplication::primaryScreen();
        if (!scr || !m_view) return;
        const QPoint cur = QCursor::pos();
        const int vw = std::max(1, m_view->width());
        const int vh = std::max(1, m_view->height());
        const int capW = std::max(32, static_cast<int>(vw / m_zoom));
        const int capH = std::max(32, static_cast<int>(vh / m_zoom));
        const QRect sg = scr->geometry();
        const int cx = std::clamp(cur.x() - capW / 2, sg.x(), sg.x() + sg.width() - capW);
        const int cy = std::clamp(cur.y() - capH / 2, sg.y(), sg.y() + sg.height() - capH);
        const QPixmap pm = scr->grabWindow(0, cx, cy, capW, capH);
        if (!pm.isNull()) {
            m_view->setPixmap(pm.scaled(vw, vh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        }
    }

    double m_zoom{2.0};
    QLabel* m_zoomLbl{nullptr};
    QLabel* m_view{nullptr};
    QTimer m_timer;
};

}  // namespace

int main(int argc, char* argv[]) {
    bool verify = false;
    bool magnifier = false;
    bool highContrast = false;
    bool lightMode = false;
    int zoomPct = 200;
    QString layout = QStringLiteral("en");

    giri::shell::ConfigStore store;
    giri::shell::AccessibilitySettings a11y;
    (void)giri::shell::AccessibilityConfig::load(
        giri::shell::AccessibilityConfig::defaultPath(store.configDir()), a11y);
    highContrast = a11y.highContrast;
    zoomPct = a11y.magnifierZoomPct;
    layout = QString::fromStdString(a11y.oskLayout);

    giri::shell::PersonalizationConfig pcfg;
    giri::shell::DockModel dock;
    if (store.load(pcfg, dock)) {
        lightMode = (pcfg.appearance().themeMode == giri::shell::ThemeMode::Light);
    }

    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--verify") {
            verify = true;
            if (std::getenv("QT_QPA_PLATFORM") == nullptr) {
                qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
            }
        } else if (arg == "--magnifier") {
            magnifier = true;
        } else if (arg == "--high-contrast") {
            highContrast = true;
        } else if (arg == "--light") {
            lightMode = true;
        } else if (arg == "--layout" && i + 1 < argc) {
            layout = QString::fromLatin1(argv[++i]);
        } else if (arg == "--zoom" && i + 1 < argc) {
            zoomPct = std::clamp(std::atoi(argv[++i]), 150, 400);
        }
    }

    QApplication app(argc, argv);
    if (magnifier) {
        GiriMagnifierWindow mag(zoomPct, verify);
        if (verify) {
            std::cout << "GIRI_MAGNIFIER_NATIVE_OK zoom=" << zoomPct << "\n";
            return 0;
        }
        mag.show();
        return app.exec();
    }

    GiriOskWindow win(layout, highContrast, lightMode, verify);
    if (verify) {
#ifdef GIRI_OSK_HAVE_XTEST
        const char* backend = "xtest";
#else
        const char* backend = "xdotool-fallback";
#endif
        std::cout << "GIRI_OSK_NATIVE_OK keys=" << win.keyCount() << " backend=" << backend << "\n";
        return 0;
    }
    win.show();
    return app.exec();
}
