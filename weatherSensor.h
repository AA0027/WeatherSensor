#pragma once

#include <QByteArray>
#include <QObject>
#include <QSerialPort>
#include <QTimer>
#include <QStringList>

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
    void requestWS();
    void onWSTimeout();
    void resetWS();
    friend class SensorTest;
    void readWS();
    void consumeWS(const QByteArray& received);
    void readCS();
    void consumeCS(const QByteArray& received);
    void report(const QString& text);
    void flushMessages();
    void handlePortError(QSerialPort& port, QSerialPort::SerialPortError error);
    void processWSFrame(const std::uint8_t* data, DB::Id csId);
    void flushCSBuffer(bool endedByIdle);
    void saveCSV();

    QSerialPort wsPort;
    QSerialPort csPort;
    QIODevice* wsOutput = &wsPort;
    DB::Id requestCursor = 0;
    std::optional<DB::Id> activeCS;
    QTimer wsRecoveryTimer;
    QTimer wsResponseTimer;
    QTimer csIdleTimer;
    QByteArray wsRequest;
    QByteArray wsBuffer;
    QByteArray csBuffer;
    std::vector<Channel> channels;
    std::unique_ptr<DB> db;
    QString csTime;
    QTimer logTimer;
    QStringList logLines;
    bool hasSamples = false;
    bool running = false;
    bool discardCSFrame = false;
};
