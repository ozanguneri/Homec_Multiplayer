#include "FantasyButton.h"

#include <QPainter>
#include <QLinearGradient>
#include <QFontMetrics>

// ────────────────────────────────────────────────────────────────
FantasyButton::FantasyButton(const QString& text, ButtonType type, QWidget* parent)
    : QPushButton(text, parent)
    , m_type(type)
{
    setCursor(Qt::PointingHandCursor);

    switch (type) {
    case Play:       setMinimumSize(200, 48); break;
    case Menu:       setMinimumSize(140, 38); setMaximumHeight(42); break;
    case Quit:       setMinimumSize(90, 36);  break;
    case WindowCtrl: setMinimumSize(24, 20);  break;
    default:         setMinimumSize(100, 30); break;
    }
}

void FantasyButton::setButtonType(ButtonType type)
{
    m_type = type;
    update();
}

// ────────────────────────────────────────────────────────────────
void FantasyButton::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF r = rect().adjusted(1, 1, -1, -1);
    const bool pressed = isDown();

    // ── Determine palette per style ─────────────────────────
    QColor gradTop, gradBot, border, textCol, glowCol;

    switch (m_type) {
    case Play:
        gradTop  = m_hovered ? QColor(90, 160, 70)  : QColor(60, 130, 50);
        gradBot  = m_hovered ? QColor(50, 110, 40)   : QColor(35, 85, 30);
        border   = QColor(120, 200, 90);
        textCol  = Qt::white;
        glowCol  = QColor(100, 200, 80, 60);
        break;
    case Quit:
        gradTop  = m_hovered ? QColor(160, 50, 40)  : QColor(130, 35, 30);
        gradBot  = m_hovered ? QColor(110, 30, 25)   : QColor(85, 20, 18);
        border   = QColor(180, 70, 60);
        textCol  = QColor(240, 220, 200);
        glowCol  = QColor(200, 60, 40, 40);
        break;
    case Menu:
        gradTop  = m_hovered ? QColor(70, 60, 40)   : QColor(50, 43, 28);
        gradBot  = m_hovered ? QColor(50, 42, 28)    : QColor(35, 30, 18);
        border   = m_hovered ? QColor(200, 168, 80)  : QColor(139, 115, 85);
        textCol  = m_hovered ? QColor(255, 230, 160) : QColor(200, 180, 140);
        glowCol  = QColor(200, 168, 80, 30);
        break;
    case WindowCtrl:
        gradTop  = m_hovered ? QColor(60, 52, 36)   : QColor(40, 35, 24);
        gradBot  = m_hovered ? QColor(42, 36, 22)    : QColor(28, 24, 14);
        border   = m_hovered ? QColor(180, 150, 80)  : QColor(90, 74, 42);
        textCol  = m_hovered ? QColor(240, 220, 170) : QColor(160, 140, 100);
        glowCol  = QColor(0, 0, 0, 0);
        break;
    default: // Action
        gradTop  = m_hovered ? QColor(65, 55, 38)   : QColor(50, 43, 28);
        gradBot  = m_hovered ? QColor(45, 38, 22)    : QColor(32, 27, 16);
        border   = m_hovered ? QColor(200, 168, 80)  : QColor(120, 100, 65);
        textCol  = m_hovered ? QColor(240, 220, 170) : QColor(200, 180, 140);
        glowCol  = QColor(200, 168, 80, 20);
        break;
    }

    // Disabled override
    if (!isEnabled()) {
        gradTop = QColor(35, 33, 28);
        gradBot = QColor(25, 23, 18);
        border  = QColor(55, 50, 40);
        textCol = QColor(80, 75, 65);
        glowCol = QColor(0, 0, 0, 0);
    }

    if (pressed) {
        gradTop = gradTop.darker(130);
        gradBot = gradBot.darker(130);
    }

    // ── Outer glow (Play button hover only) ─────────────────
    if (m_hovered && m_type == Play && isEnabled()) {
        p.setPen(QPen(glowCol, 4));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r.adjusted(-2, -2, 2, 2), 8, 8);
    }

    // ── Body gradient ───────────────────────────────────────
    QLinearGradient grad(0, r.top(), 0, r.bottom());
    grad.setColorAt(0, gradTop);
    grad.setColorAt(1, gradBot);

    p.setPen(QPen(border, 1.5));
    p.setBrush(grad);
    const qreal radius = (m_type == WindowCtrl) ? 3.0 : 5.0;
    p.drawRoundedRect(r, radius, radius);

    // ── Inner highlight stripe at top ───────────────────────
    p.setPen(QPen(QColor(255, 255, 255, pressed ? 8 : 22), 1));
    p.drawLine(QPointF(r.left() + radius, r.top() + 1.5),
               QPointF(r.right() - radius, r.top() + 1.5));

    // ── Text ────────────────────────────────────────────────
    QFont f = font();
    switch (m_type) {
    case Play:
        f.setPointSize(14);
        f.setBold(true);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 3);
        break;
    case Menu:
        f.setPointSize(10);
        f.setBold(true);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
        break;
    case WindowCtrl:
        f.setPointSize(9);
        f.setBold(true);
        break;
    default:
        f.setPointSize(9);
        f.setBold(true);
        break;
    }
    p.setFont(f);

    QRectF textRect = r;
    if (pressed)
        textRect.translate(0, 1);

    // Text shadow for larger buttons
    if (m_type == Play || m_type == Menu) {
        p.setPen(QColor(0, 0, 0, 120));
        p.drawText(textRect.translated(0, 1.5), Qt::AlignCenter, text());
    }

    // Draw icon + text, or text only
    p.setPen(textCol);
    if (!icon().isNull()) {
        const QPixmap ico = icon().pixmap(18, 18);
        const int tw = QFontMetrics(f).horizontalAdvance(text());
        const int totalW = ico.width() + 8 + tw;
        int sx = static_cast<int>((width() - totalW) / 2);
        int iy = static_cast<int>((height() - ico.height()) / 2);
        if (pressed) { iy += 1; }
        p.drawPixmap(sx, iy, ico);
        QRectF tr = textRect;
        tr.setLeft(sx + ico.width() + 8);
        p.drawText(tr, Qt::AlignVCenter | Qt::AlignLeft, text());
    } else {
        p.drawText(textRect, Qt::AlignCenter, text());
    }
}

// ────────────────────────────────────────────────────────────────
void FantasyButton::enterEvent(QEnterEvent* event)
{
    m_hovered = true;
    update();
    QPushButton::enterEvent(event);
}

void FantasyButton::leaveEvent(QEvent* event)
{
    m_hovered = false;
    update();
    QPushButton::leaveEvent(event);
}
