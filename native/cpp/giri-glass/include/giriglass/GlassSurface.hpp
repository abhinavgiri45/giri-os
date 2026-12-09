#pragma once

#include "giriglass/GlassTokens.hpp"

#include <QFrame>

namespace giri::glass {

class GlassSurface : public QFrame {
    Q_OBJECT

public:
    explicit GlassSurface(GlassLevel level = GlassLevel::Level2_Standard, QWidget* parent = nullptr);

    GlassLevel glassLevel() const noexcept { return m_level; }
    void setGlassLevel(GlassLevel level);

    bool accentBorder() const noexcept { return m_accentBorder; }
    void setAccentBorder(bool enabled);

    bool hovered() const noexcept { return m_hovered; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private slots:
    void handleThemeChanged();

private:
    GlassLevel m_level;
    bool m_accentBorder{false};
    bool m_hovered{false};
};

}  // namespace giri::glass
