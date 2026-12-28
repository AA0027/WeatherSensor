#include "mainwindow.h"
#include "weatherSensor.h"

#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent), sensor(new WeatherSensor)
{
    auto* widget = new QWidget(this);
    auto* layout = new QVBoxLayout(widget);
    auto* button = new QPushButton(tr("START"), widget);
    auto* display = new QPlainTextEdit(widget);
    display->setReadOnly(true);
    display->setMaximumBlockCount(1000);

    layout->addWidget(button, 0, Qt::AlignLeft);
    layout->addWidget(display);
    setCentralWidget(widget);

    sensor->moveToThread(&worker);
    connect(&worker, &QThread::finished, sensor, &QObject::deleteLater);
    connect(button, &QPushButton::clicked, button, [button] { button->setEnabled(false); });
    connect(button, &QPushButton::clicked, sensor, [sensor = sensor] {
        if (sensor->isRunning()) sensor->stop();
        else sensor->start();
    });
    connect(sensor, &WeatherSensor::runningChanged, button, [button](bool running) {
        button->setText(running ? tr("STOP") : tr("START"));
        button->setEnabled(true);
    });
    connect(sensor, &WeatherSensor::message, display, &QPlainTextEdit::appendPlainText);
    worker.start();
}

MainWindow::~MainWindow()
{
    QMetaObject::invokeMethod(sensor, &WeatherSensor::stop, Qt::BlockingQueuedConnection);
    worker.quit();
    worker.wait();
}
