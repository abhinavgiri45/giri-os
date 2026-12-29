#include "giriglass/GiriBranding.hpp"
#include "girishell/NightLightModel.hpp"

#include <QApplication>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using girishell::NightLightConfig;
using girishell::NightLightModel;
using girishell::NightLightPreset;

namespace {

std::string configPath() {
    const char* home = std::getenv("HOME");
    return (home && *home != '\0') ? std::string(home) + "/.config/giri/nightlight.json" : std::string();
}

bool applyGammaXrandr(const std::string& gamma) {
    if (!NightLightModel::isValidGamma(gamma)) {
        return false;
    }
    QProcess query;
    query.start(QStringLiteral("xrandr"), {QStringLiteral("--query")});
    if (!query.waitForFinished(3000) || query.exitCode() != 0) {
        return false;
    }
    std::istringstream iss(QString::fromUtf8(query.readAllStandardOutput()).toStdString());
    std::string line;
    std::vector<std::string> outputs;
    while (std::getline(iss, line)) {
        if (line.find(" connected") != std::string::npos) {
            std::istringstream ls(line);
            std::string name;
            ls >> name;
            if (!name.empty()) {
                outputs.push_back(name);
            }
        }
    }
    const QString g = QString::fromStdString(gamma);
    if (outputs.empty()) {
        return QProcess::execute(QStringLiteral("xrandr"), {QStringLiteral("--gamma"), g}) == 0;
    }
    bool allOk = true;
    for (const auto& out : outputs) {
        const int rc = QProcess::execute(
            QStringLiteral("xrandr"),
            {QStringLiteral("--output"), QString::fromStdString(out), QStringLiteral("--gamma"), g});
        if (rc != 0) {
            allOk = false;
        }
    }
    return allOk;
}

class NightLightWindow final : public QWidget {
public:
    explicit NightLightWindow(QWidget* parent = nullptr)
        : QWidget(parent)
        , m_cfgPath(configPath()) {
        (void)NightLightModel::loadConfig(m_cfgPath, m_cfg);
        setWindowTitle(QStringLiteral("Giri Night Light"));
        setWindowIcon(giri::glass::GiriBranding::brandIcon());
        resize(380, 290);
        setStyleSheet(QStringLiteral(
            "QWidget#Root { background: #080C1A; color: #E2EEFF; }"
            "QLabel#Title { font-size: 15px; font-weight: 700; color: #38BDF8; }"
            "QPushButton { background: #16233D; color: #E2EEFF; border: 1px solid rgba(56,189,248,95); border-radius: 8px; padding: 9px; font-weight: 600; }"
            "QPushButton:hover { background: #22365C; }"
        ));
        setObjectName(QStringLiteral("Root"));

        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(20, 18, 20, 18);
        lay->setSpacing(10);

        auto* title = new QLabel(QStringLiteral("GIRI NIGHT LIGHT"));
        title->setObjectName(QStringLiteral("Title"));
        m_status = new QLabel(QStringLiteral("Current preset: %1").arg(QString::fromStdString(m_cfg.currentPreset)));
        lay->addWidget(title);
        lay->addWidget(m_status);

        for (const auto& p : NightLightModel::presets()) {
            auto* btn = new QPushButton(QString::fromStdString(p.name));
            const std::string key = p.key;
            const std::string gamma = p.gamma;
            const std::string label = p.name;
            connect(btn, &QPushButton::clicked, this, [this, key, gamma, label] {
                if (NightLightModel::applyPreset(m_cfg, key)) {
                    (void)NightLightModel::saveConfigAtomic(m_cfgPath, m_cfg);
                    const bool applied = applyGammaXrandr(gamma);
                    m_status->setText(applied
                        ? QStringLiteral("Applied: %1").arg(QString::fromStdString(label))
                        : QStringLiteral("Saved: %1 (xrandr unavailable)").arg(QString::fromStdString(label)));
                }
            });
            lay->addWidget(btn);
        }
        lay->addStretch();
    }

private:
    std::string m_cfgPath;
    NightLightConfig m_cfg;
    QLabel* m_status = nullptr;
};

} // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        std::string cmd(argv[1]);
        if (cmd == "--verify") {
            NightLightConfig cfg;
            const bool ok = NightLightModel::applyPreset(cfg, "warm") && cfg.enabled &&
                            NightLightModel::applyPreset(cfg, "day") && !cfg.enabled;
            if (!ok) {
                std::cerr << "GIRI_NIGHTLIGHT_NATIVE_VERIFY_FAIL\n";
                return 1;
            }
            std::cout << "GIRI_NIGHTLIGHT_NATIVE_OK presets=" << NightLightModel::presets().size() << "\n";
            return 0;
        }
        NightLightConfig cfg;
        const std::string path = configPath();
        if (!path.empty()) {
            (void)NightLightModel::loadConfig(path, cfg);
        }
        std::string target;
        if (cmd == "--toggle" || cmd == "-t" || cmd == "toggle") {
            std::string label = NightLightModel::toggle(cfg);
            NightLightPreset p;
            (void)NightLightModel::findPreset(cfg.currentPreset, p);
            if (!path.empty()) {
                (void)NightLightModel::saveConfigAtomic(path, cfg);
            }
            (void)applyGammaXrandr(p.gamma);
            std::cout << "Night Light toggled: " << label << "\n";
            return 0;
        }
        if (cmd == "--day" || cmd == "day" || cmd == "--off" || cmd == "off") target = "day";
        else if (cmd == "--sunset" || cmd == "sunset") target = "sunset";
        else if (cmd == "--warm" || cmd == "warm" || cmd == "--night" || cmd == "night") target = "warm";
        else if (cmd == "--bedtime" || cmd == "bedtime") target = "bedtime";
        else {
            std::cerr << "Unknown argument: " << cmd << "\n";
            return 1;
        }
        NightLightPreset p;
        if (!NightLightModel::findPreset(target, p) || !NightLightModel::applyPreset(cfg, target)) {
            return 1;
        }
        if (!path.empty()) {
            (void)NightLightModel::saveConfigAtomic(path, cfg);
        }
        (void)applyGammaXrandr(p.gamma);
        std::cout << "Night Light set to " << p.name << "\n";
        return 0;
    }

    QApplication app(argc, argv);
    NightLightWindow win;
    win.show();
    return app.exec();
}
