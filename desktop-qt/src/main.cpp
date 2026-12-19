#include <QApplication>
#include "mainwindow.h"

int main(int argc, char* argv[]) {
    // Pure CPU-rendered Qt6 Widgets: no QML, no OpenGL, no GPU context.
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Sonidex"));
    app.setOrganizationName(QStringLiteral("Sonidex"));

    MainWindow w;
    w.show();
    return app.exec();
}
