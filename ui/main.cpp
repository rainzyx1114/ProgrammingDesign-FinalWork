#include "mainwindow.h"
#include "theme.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    Theme::install(a);
    MainWindow w;
    w.show();
    if (argc > 1) w.openSourceFile(QString::fromLocal8Bit(argv[1]));
    return a.exec();
}
