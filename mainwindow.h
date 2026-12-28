#pragma once

#include <QMainWindow>

#include "weatherSensor.h"

class MainWindow : public QMainWindow
{
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

private:
    WeatherSensor sensor;
};
