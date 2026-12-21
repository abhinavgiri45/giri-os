/*
 * Giri OS — Native C++20 / Qt6 Control Center & Personalization Studio
 *
 * Manages validated per-user ~/.config/giri/{appearance,desktop,dock-pins}.json
 * via GiriOS::shell_core::ConfigStore with Preview / Apply / Revert /
 * Restore Defaults / Intel HD 2000 Low-Power Preset / Restore Default Dock,
 * plus honest hardware diagnostics from libgirihw.
 */

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <iostream>
#include <string>

#include "girishell/ConfigStore.hpp"
#include "girishell/DockModel.hpp"
#include "girishell/PersonalizationConfig.hpp"

extern "C" {
#include "girihw/girihw.h"
}

namespace {

class GiriControlNative final : public QWidget {
public:
    explicit GiriControlNative(bool verifyMode = false) : QWidget(nullptr) {
        (void)verifyMode;
        m_store.load(m_cfg, m_dock);
        m_cfg.beginPreview();

        setWindowTitle(QStringLiteral("Giri Control — Native System Settings"));
        resize(880, 580);
        setStyleSheet(QStringLiteral(
            "QWidget { background: #080d1a; color: #f1f5f9; }"
            "QTabWidget::pane { border: 1px solid #1e2f52; border-radius: 12px; background: #0a1122; }"
            "QTabBar::tab { background: #101a30; padding: 8px 16px; border-radius: 8px; margin-right: 4px; }"
            "QTabBar::tab:selected { background: #1a3363; color: #00d2ff; }"
            "QPushButton { background: #162442; border: 1px solid #22365c; border-radius: 8px; padding: 7px 14px; font-weight: 600; }"
        ));

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 16, 18, 16);

        auto* title = new QLabel(QStringLiteral("Giri Control — Personalization & System"), this);
        title->setStyleSheet(QStringLiteral("font-size: 19px; font-weight: 700; color: #00d2ff;"));
        root->addWidget(title);

        auto* tabs = new QTabWidget(this);
        tabs->addTab(buildPersonalizationTab(), QStringLiteral("Appearance & Dock"));
        tabs->addTab(buildHardwareTab(), QStringLiteral("Hardware"));
        root->addWidget(tabs, 1);

        auto* bar = new QHBoxLayout();
        auto* btnApply = new QPushButton(QStringLiteral("Apply & Save"), this);
        btnApply->setStyleSheet(QStringLiteral("background: #2563eb; color: #ffffff;"));
        connect(btnApply, &QPushButton::clicked, this, [this]() { applyAndSave(); });
        bar->addWidget(btnApply);

        auto* btnRevert = new QPushButton(QStringLiteral("Revert"), this);
        connect(btnRevert, &QPushButton::clicked, this, [this]() {
            if (m_cfg.revertPreview()) {
                syncControlsFromConfig();
                m_cfg.beginPreview();
            }
        });
        bar->addWidget(btnRevert);

        auto* btnLowPwr = new QPushButton(QStringLiteral("Low-Power (HD 2000)"), this);
        connect(btnLowPwr, &QPushButton::clicked, this, [this]() {
            m_cfg.applyLowPowerPreset();
            m_store.save(m_cfg, m_dock);
            syncControlsFromConfig();
            m_cfg.beginPreview();
        });
        bar->addWidget(btnLowPwr);

        auto* btnReset = new QPushButton(QStringLiteral("Restore Defaults"), this);
        connect(btnReset, &QPushButton::clicked, this, [this]() {
            m_cfg.restoreDefaults();
            m_store.save(m_cfg, m_dock);
            syncControlsFromConfig();
            m_cfg.beginPreview();
        });
        bar->addWidget(btnReset);

        bar->addStretch(1);
        auto* btnResetDock = new QPushButton(QStringLiteral("Restore Default Dock"), this);
        connect(btnResetDock, &QPushButton::clicked, this, [this]() {
            m_dock.restoreDefaults();
            m_store.save(m_cfg, m_dock);
        });
        bar->addWidget(btnResetDock);
        root->addLayout(bar);

        syncControlsFromConfig();
    }

    bool selfVerify() {
        m_cfg.applyLowPowerPreset();
        const bool lpOk = (m_cfg.appearance().blurIntensity == 0 && m_cfg.appearance().reducedMotion);
        m_cfg.restoreDefaults();
        return lpOk && m_cfg.appearance().surfaceStyle == giri::shell::SurfaceStyle::Glass;
    }

private:
    QWidget* buildPersonalizationTab() {
        auto* page = new QWidget(this);
        auto* form = new QFormLayout(page);
        form->setContentsMargins(20, 20, 20, 20);
        form->setSpacing(12);

        m_themeBox = new QComboBox(page);
        m_themeBox->addItems({QStringLiteral("dark"), QStringLiteral("light"), QStringLiteral("auto")});
        form->addRow(QStringLiteral("Theme Mode:"), m_themeBox);

        m_surfaceBox = new QComboBox(page);
        m_surfaceBox->addItems({QStringLiteral("glass"), QStringLiteral("balanced"), QStringLiteral("solid")});
        form->addRow(QStringLiteral("Surface Style:"), m_surfaceBox);

        m_cornerBox = new QComboBox(page);
        m_cornerBox->addItems({QStringLiteral("sharp"), QStringLiteral("rounded"), QStringLiteral("pill")});
        form->addRow(QStringLiteral("Corner Radius:"), m_cornerBox);

        m_transSlider = new QSlider(Qt::Horizontal, page);
        m_transSlider->setRange(0, 100);
        form->addRow(QStringLiteral("Transparency Intensity:"), m_transSlider);

        m_blurSlider = new QSlider(Qt::Horizontal, page);
        m_blurSlider->setRange(0, 100);
        form->addRow(QStringLiteral("Blur Intensity:"), m_blurSlider);

        m_reducedChk = new QCheckBox(QStringLiteral("Reduced Motion (recommended on Intel HD 2000)"), page);
        form->addRow(QStringLiteral("Animations:"), m_reducedChk);

        m_dockSizeBox = new QComboBox(page);
        m_dockSizeBox->addItems({QStringLiteral("compact"), QStringLiteral("standard"), QStringLiteral("large")});
        form->addRow(QStringLiteral("Dock Size:"), m_dockSizeBox);

        m_iconSpin = new QSpinBox(page);
        m_iconSpin->setRange(22, 34);
        form->addRow(QStringLiteral("Dock Icon Size (px):"), m_iconSpin);

        m_autoHideChk = new QCheckBox(QStringLiteral("Auto-hide Dock"), page);
        form->addRow(QStringLiteral("Dock Visibility:"), m_autoHideChk);

        m_clock24Chk = new QCheckBox(QStringLiteral("Use 24-hour clock format"), page);
        form->addRow(QStringLiteral("Clock Format:"), m_clock24Chk);

        m_showSecChk = new QCheckBox(QStringLiteral("Show seconds in Topbar clock"), page);
        form->addRow(QStringLiteral("Clock Detail:"), m_showSecChk);

        m_lockTimeoutBox = new QComboBox(page);
        m_lockTimeoutBox->addItems({QStringLiteral("0"), QStringLiteral("300"), QStringLiteral("600"), QStringLiteral("900"), QStringLiteral("1800")});
        form->addRow(QStringLiteral("Lock Timeout (s):"), m_lockTimeoutBox);

        return page;
    }

    QWidget* buildHardwareTab() {
        auto* page = new QWidget(this);
        auto* form = new QFormLayout(page);
        form->setContentsMargins(20, 20, 20, 20);
        form->setSpacing(10);

        giri_hw_system_profile_t hw{};
        if (giri_hw_detect(nullptr, &hw) == GIRI_HW_OK) {
            form->addRow(QStringLiteral("CPU:"), new QLabel(QString::fromUtf8(hw.cpu.model), page));
            form->addRow(QStringLiteral("RAM (GiB):"), new QLabel(QString::number(hw.ram.total_gib, 'f', 2), page));
            form->addRow(QStringLiteral("GPU:"), new QLabel(QString::fromUtf8(hw.gpu.model), page));
            form->addRow(QStringLiteral("GPU Driver:"), new QLabel(QString::fromUtf8(hw.gpu.driver), page));
            form->addRow(QStringLiteral("Graphics Profile:"), new QLabel(QString::fromUtf8(hw.profile_name), page));
            form->addRow(QStringLiteral("Recommended Glass Tier:"), new QLabel(QString::fromUtf8(giri_hw_glass_tier_name(hw.glass_tier)), page));
        } else {
            form->addRow(QStringLiteral("Status:"), new QLabel(QStringLiteral("Hardware detection unavailable in this environment."), page));
        }
        return page;
    }

    void syncControlsFromConfig() {
        m_themeBox->setCurrentIndex(static_cast<int>(m_cfg.appearance().themeMode));
        m_surfaceBox->setCurrentIndex(static_cast<int>(m_cfg.appearance().surfaceStyle));
        m_cornerBox->setCurrentIndex(static_cast<int>(m_cfg.appearance().cornerRadius));
        m_transSlider->setValue(m_cfg.appearance().transparencyIntensity);
        m_blurSlider->setValue(m_cfg.appearance().blurIntensity);
        m_reducedChk->setChecked(m_cfg.appearance().reducedMotion);
        m_dockSizeBox->setCurrentIndex(static_cast<int>(m_cfg.desktop().dockSize));
        m_iconSpin->setValue(m_cfg.desktop().dockIconSize);
        m_autoHideChk->setChecked(m_cfg.desktop().dockAutoHide);
        m_clock24Chk->setChecked(m_cfg.desktop().clock24h);
        m_showSecChk->setChecked(m_cfg.desktop().showSeconds);
        m_lockTimeoutBox->setCurrentText(QString::number(m_cfg.desktop().lockTimeoutSeconds));
    }

    void applyAndSave() {
        m_cfg.appearance().themeMode = static_cast<giri::shell::ThemeMode>(m_themeBox->currentIndex());
        m_cfg.appearance().surfaceStyle = static_cast<giri::shell::SurfaceStyle>(m_surfaceBox->currentIndex());
        m_cfg.appearance().cornerRadius = static_cast<giri::shell::CornerRadiusStyle>(m_cornerBox->currentIndex());
        m_cfg.appearance().transparencyIntensity = m_transSlider->value();
        m_cfg.appearance().blurIntensity = m_blurSlider->value();
        m_cfg.appearance().reducedMotion = m_reducedChk->isChecked();
        m_cfg.desktop().dockSize = static_cast<giri::shell::DockSize>(m_dockSizeBox->currentIndex());
        m_cfg.desktop().dockIconSize = m_iconSpin->value();
        m_cfg.desktop().dockAutoHide = m_autoHideChk->isChecked();
        m_cfg.desktop().clock24h = m_clock24Chk->isChecked();
        m_cfg.desktop().showSeconds = m_showSecChk->isChecked();
        m_cfg.desktop().lockTimeoutSeconds = m_lockTimeoutBox->currentText().toInt();
        m_cfg.commitPreview();
        m_store.save(m_cfg, m_dock);
        m_cfg.beginPreview();
    }

    giri::shell::PersonalizationConfig m_cfg;
    giri::shell::DockModel m_dock;
    giri::shell::ConfigStore m_store;

    QComboBox* m_themeBox{nullptr};
    QComboBox* m_surfaceBox{nullptr};
    QComboBox* m_cornerBox{nullptr};
    QSlider* m_transSlider{nullptr};
    QSlider* m_blurSlider{nullptr};
    QCheckBox* m_reducedChk{nullptr};
    QComboBox* m_dockSizeBox{nullptr};
    QSpinBox* m_iconSpin{nullptr};
    QCheckBox* m_autoHideChk{nullptr};
    QCheckBox* m_clock24Chk{nullptr};
    QCheckBox* m_showSecChk{nullptr};
    QComboBox* m_lockTimeoutBox{nullptr};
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
    GiriControlNative win(verify);
    if (verify) {
        if (!win.selfVerify()) {
            return 1;
        }
        std::cout << "GIRI_CONTROL_NATIVE_OK\n";
        return 0;
    }
    win.show();
    return app.exec();
}
