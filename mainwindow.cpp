#include "mainwindow.h"

#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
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

    connect(button, &QPushButton::clicked, this, [this] {
        if (sensor.isRunning()) {
            sensor.stop();
        } else {
            sensor.start();
        }
    });
    connect(&sensor, &WeatherSensor::runningChanged, button, [button](bool running) {
        button->setText(running ? tr("STOP") : tr("START"));
    });
    connect(&sensor, &WeatherSensor::message, display, &QPlainTextEdit::appendPlainText);
}

MainWindow::~MainWindow()
{
    sensor.stop();
}
