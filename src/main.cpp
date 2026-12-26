#include "MainWindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("kore"));
    QApplication::setApplicationName(QStringLiteral("kore"));
    QApplication::setApplicationVersion(QStringLiteral("0.3.0"));

    MainWindow window;
    window.show();

    return QApplication::exec();
}
