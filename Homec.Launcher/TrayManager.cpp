#include "TrayManager.h"

#include <QAction>
#include <QMenu>
#include <QIcon>
#include <QWidget>
#include <QFileInfo>

// ────────────────────────────────────────────────────────────────
TrayManager::TrayManager(QWidget* mainWindow, QObject* parent)
    : QObject(parent)
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    // Try loading a custom icon; fall back to the application icon
    QIcon ico;
    if (QFileInfo::exists("assets/icon.png"))
        ico = QIcon("assets/icon.png");
    else
        ico = mainWindow->windowIcon();

    m_trayIcon = new QSystemTrayIcon(ico, this);
    m_trayIcon->setToolTip("Homec Launcher");

    // Context menu
    m_menu = new QMenu;
    m_showAct = m_menu->addAction("Show Launcher");
    m_menu->addSeparator();
    m_quitAct = m_menu->addAction("Quit");

    m_trayIcon->setContextMenu(m_menu);

    connect(m_showAct, &QAction::triggered, this, &TrayManager::showRequested);
    connect(m_quitAct, &QAction::triggered, this, &TrayManager::quitRequested);
    connect(m_trayIcon, &QSystemTrayIcon::activated,
            this, &TrayManager::onActivated);

    m_trayIcon->show();
}

TrayManager::~TrayManager()
{
    delete m_menu;   // QMenu is not parented to a QWidget here
}

// ────────────────────────────────────────────────────────────────
void TrayManager::showBalloon(const QString& title, const QString& message,
                              QSystemTrayIcon::MessageIcon icon, int durationMs)
{
    if (m_trayIcon)
        m_trayIcon->showMessage(title, message, icon, durationMs);
}

bool TrayManager::isAvailable() const
{
    return m_trayIcon != nullptr;
}

void TrayManager::onActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::DoubleClick ||
        reason == QSystemTrayIcon::Trigger)
    {
        emit showRequested();
    }
}
