#pragma once

#include <QMainWindow>

#include <QThread>

class WeatherSensor;

class MainWindow : public QMainWindow
{
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

private:
    QThread worker;
    WeatherSensor* sensor;
};
