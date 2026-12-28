#include <QApplication>
#include "mainwindow.h"


int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    MainWindow w;

    w.setMinimumSize(450, 500);

    w.show();

    return app.exec();
}
