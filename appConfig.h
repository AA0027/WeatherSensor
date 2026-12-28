#pragma once

#include <QString>
#include <vector>

#include "weatherData.h"

struct AppConfig
{
    QString databasePath;
    QString wsPort;
    QString csPort;
    int intervalMs;
    int timeoutMs;
    std::vector<Channel> channels;

    static AppConfig load();
};
