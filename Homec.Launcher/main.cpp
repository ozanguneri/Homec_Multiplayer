#include <QApplication>
#include <QDir>
#include "MainWindow.h"

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName("Homec Launcher");
    app.setApplicationVersion("1.0.0");
    app.setOrganizationName("Homec");
    app.setQuitOnLastWindowClosed(false);   // keep running in tray

    // Ensure working directory is beside the executable
    QDir::setCurrent(QCoreApplication::applicationDirPath());

    MainWindow window;
    window.show();

    return app.exec();
}
