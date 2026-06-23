#pragma once

#include <QPushButton>

/// Custom-painted button with fantasy MMORPG visual styles.
class FantasyButton : public QPushButton
{
    Q_OBJECT
public:
    enum ButtonType { Menu, Play, Quit, Action, WindowCtrl };

    explicit FantasyButton(const QString& text,
                           ButtonType type = Action,
                           QWidget* parent = nullptr);

    void setButtonType(ButtonType type);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    ButtonType m_type;
    bool       m_hovered = false;
};
