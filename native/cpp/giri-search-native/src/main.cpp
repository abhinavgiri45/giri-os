#include "giriglass/GiriBranding.hpp"
#include "girishell/AppDiscovery.hpp"
#include "girishell/QuickSearchModel.hpp"

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QProcess>
#include <QVBoxLayout>
#include <QWidget>

#include <iostream>
#include <string>
#include <vector>

using girishell::QuickSearchModel;
using girishell::SafeCalculator;
using girishell::SearchResult;
using girishell::SearchResultKind;

namespace {

std::vector<SearchResult> loadAppResults() {
    std::vector<SearchResult> out;
    auto apps = giri::shell::discoverApplications({}, true);
    out.reserve(apps.size());
    for (const auto& app : apps) {
        if (app.argv.empty()) {
            continue;
        }
        SearchResult sr;
        sr.kind = SearchResultKind::Application;
        sr.title = app.name;
        sr.subtitle = app.comment.empty() ? app.category : app.comment;
        sr.id = app.desktopId;
        sr.execArgv = app.argv;
        out.push_back(std::move(sr));
    }
    return out;
}

class QuickSearchHud final : public QWidget {
public:
    explicit QuickSearchHud(QWidget* parent = nullptr)
        : QWidget(parent)
        , m_apps(loadAppResults()) {
        setWindowTitle(QStringLiteral("Giri Quick Search"));
        setWindowIcon(giri::glass::GiriBranding::brandIcon());
        setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint);
        resize(640, 420);
        setStyleSheet(QStringLiteral(
            "QWidget#Root { background: rgba(8,14,28,238); border: 1px solid rgba(56,189,248,130); border-radius: 16px; }"
            "QLineEdit { background: rgba(15,25,48,220); color: #F1F5F9; border: 1px solid rgba(56,189,248,120); border-radius: 10px; padding: 12px 14px; font-size: 16px; }"
            "QListWidget { background: transparent; border: none; color: #E2EEFF; font-size: 13px; }"
            "QListWidget::item { padding: 10px 12px; border-radius: 8px; }"
            "QListWidget::item:selected { background: rgba(37,99,235,190); color: #FFFFFF; }"
        ));
        setObjectName(QStringLiteral("Root"));

        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(16, 16, 16, 16);
        lay->setSpacing(10);

        m_input = new QLineEdit;
        m_input->setPlaceholderText(QStringLiteral("Search apps, run actions, or calculate (e.g. sqrt(144)+8)..."));
        m_list = new QListWidget;

        lay->addWidget(m_input);
        lay->addWidget(m_list, 1);

        connect(m_input, &QLineEdit::textChanged, this, &QuickSearchHud::refresh);
        connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem*) { activateSelected(); });
        m_input->installEventFilter(this);

        refresh(QString());
        m_input->setFocus();
    }

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (obj == m_input && ev->type() == QEvent::KeyPress) {
            auto* ke = static_cast<QKeyEvent*>(ev);
            if (ke->key() == Qt::Key_Escape) {
                close();
                return true;
            }
            if (ke->key() == Qt::Key_Down) {
                int next = m_list->currentRow() + 1;
                if (next < m_list->count()) m_list->setCurrentRow(next);
                return true;
            }
            if (ke->key() == Qt::Key_Up) {
                int prev = m_list->currentRow() - 1;
                if (prev >= 0) m_list->setCurrentRow(prev);
                return true;
            }
            if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
                activateSelected();
                return true;
            }
        }
        return QWidget::eventFilter(obj, ev);
    }

private:
    std::vector<SearchResult> m_apps;
    std::vector<SearchResult> m_current;
    QLineEdit* m_input = nullptr;
    QListWidget* m_list = nullptr;

    void refresh(const QString& q) {
        m_current = QuickSearchModel::query(q.toStdString(), m_apps, 20);
        m_list->clear();
        for (const auto& r : m_current) {
            QString tag = (r.kind == SearchResultKind::Calculator) ? QStringLiteral("[Calc] ")
                        : (r.kind == SearchResultKind::Action)     ? QStringLiteral("[Action] ")
                                                                   : QStringLiteral("[App] ");
            m_list->addItem(tag + QString::fromStdString(r.title) + QStringLiteral("  —  ") + QString::fromStdString(r.subtitle));
        }
        if (m_list->count() > 0) {
            m_list->setCurrentRow(0);
        }
    }

    void activateSelected() {
        int row = m_list->currentRow();
        if (row < 0 || static_cast<std::size_t>(row) >= m_current.size()) {
            return;
        }
        const auto& chosen = m_current[static_cast<std::size_t>(row)];
        if (chosen.kind == SearchResultKind::Calculator) {
            m_input->setText(QString::fromStdString(chosen.title));
            return;
        }
        if (!chosen.execArgv.empty()) {
            QString program = QString::fromStdString(chosen.execArgv[0]);
            QStringList args;
            for (std::size_t i = 1; i < chosen.execArgv.size(); ++i) {
                args.push_back(QString::fromStdString(chosen.execArgv[i]));
            }
            (void)QProcess::startDetached(program, args);
        }
        close();
    }
};

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--verify") {
            const std::string res = SafeCalculator::formatResult("sqrt(144) + 2^3");
            if (res != "= 20") {
                std::cerr << "GIRI_SEARCH_NATIVE_VERIFY_FAIL got='" << res << "'\n";
                return 1;
            }
            std::cout << "GIRI_SEARCH_NATIVE_OK calc='" << res << "' actions=" << QuickSearchModel::builtinActions().size() << "\n";
            return 0;
        }
    }

    QApplication app(argc, argv);
    QuickSearchHud hud;
    hud.show();
    return app.exec();
}
