#pragma once

#include <QByteArray>
#include <QObject>
#include <QSerialPort>
#include <QTimer>

#include <memory>
#include <optional>
#include <vector>

#include "repo.h"

class WeatherSensor : public QObject
{
    Q_OBJECT

public:
    explicit WeatherSensor(QObject* parent = nullptr);
    bool isRunning() const;
    void start();
    void stop();

signals:
    void runningChanged(bool running);
    void message(const QString& text);

private:
    struct CsvRow
    {
        std::optional<DB::Id> csId;
        std::optional<DB::WSBatch> wsBatch;
        std::string wsDatetime;
    };

    void requestWS();
    void readWS();
    void readCS();
    void handlePortError(QSerialPort& port, QSerialPort::SerialPortError error);
    void processWSFrame(const std::uint8_t* data);
    void flushCSBuffer(bool endedByIdle);
    void saveCSV();

    QSerialPort wsPort;
    QSerialPort csPort;
    QTimer wsTimer;
    QTimer wsResponseTimer;
    QTimer csIdleTimer;
    QByteArray wsRequest;
    QByteArray wsBuffer;
    QByteArray csBuffer;
    std::vector<Channel> channels;
    std::unique_ptr<DB> db;
    std::vector<CsvRow> csvRows;
    std::optional<std::size_t> latestCSRow;
    bool running = false;
    bool discardCSFrame = false;
};
