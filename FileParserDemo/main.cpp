#include <QApplication>
#include "mainwindow.h"

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    MainWindow window;
    window.show();

    // Цикл событий обязателен: без него не работают ни сигналы между потоками,
    // ни progress, ни сама работа GUI.
    return app.exec();
}