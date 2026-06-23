#pragma once

#include <QObject>
#include <QSystemTrayIcon>

class QAction;
class QMenu;
class QWidget;

/// Manages the system tray icon, context menu and balloon notifications.
class TrayManager : public QObject
{
    Q_OBJECT
public:
    explicit TrayManager(QWidget* mainWindow, QObject* parent = nullptr);
    ~TrayManager() override;

    void showBalloon(const QString& title, const QString& message,
                     QSystemTrayIcon::MessageIcon icon = QSystemTrayIcon::Information,
                     int durationMs = 5000);
    bool isAvailable() const;

signals:
    void showRequested();
    void quitRequested();

private slots:
    void onActivated(QSystemTrayIcon::ActivationReason reason);

private:
    QSystemTrayIcon* m_trayIcon = nullptr;
    QMenu*           m_menu     = nullptr;
    QAction*         m_showAct  = nullptr;
    QAction*         m_quitAct  = nullptr;
};
