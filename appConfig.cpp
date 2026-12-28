#include "appConfig.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

AppConfig AppConfig::load()
{
    QString path = QDir(QCoreApplication::applicationDirPath()).filePath("config.json");
    if (!QFileInfo::exists(path) && QFileInfo::exists("config.json")) {
        path = QDir::current().filePath("config.json");
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        throw std::runtime_error(file.errorString().toStdString() + ": " + path.toStdString());
    }
    const QByteArray contents = file.readAll();
    const auto config = nlohmann::json::parse(contents.begin(), contents.end());
    const auto database = QString::fromStdString(config.value("db", std::string("sensor.db")));
    const auto wsPort = QString::fromStdString(config.value("ws_port", std::string("COM3")));
    const auto csPort = QString::fromStdString(config.value("cs_port", std::string("COM6")));
    if (database.isEmpty() || wsPort.isEmpty() || csPort.isEmpty()) {
        throw std::runtime_error("db, ws_port and cs_port must be set in config.json");
    }
    const auto interval = config.value("interval", 5);
    const auto timeout = config.value("timeout", 2000);
    if (interval <= 0 || interval > std::numeric_limits<int>::max() / 1000 || timeout <= 0) {
        throw std::runtime_error("Invalid interval (seconds) or timeout (milliseconds) in config.json");
    }

    AppConfig result{QFileInfo(path).absoluteDir().absoluteFilePath(database), wsPort, csPort,
                     interval * 1000, timeout, {}};
    const auto& channels = config.at("channel_list").at("channel");
    if (!channels.is_array()) {
        throw std::runtime_error("channel_list.channel must be an array");
    }

    std::set<std::uint16_t> codes;
    std::set<std::pair<std::string, std::string>> labels;
    for (const auto& entry : channels) {
        if (!entry.value("avail", false)) {
            continue;
        }
        const int code = entry.at("code").get<int>();
        const auto name = entry.at("name").get<std::string>();
        const auto unit = entry.value("unit", std::string());
        if (code < 0 || code > 0xffff || name.empty() ||
            !codes.insert(static_cast<std::uint16_t>(code)).second || !labels.emplace(name, unit).second) {
            throw std::runtime_error("Enabled channels need unique codes and unique name/unit pairs");
        }
        result.channels.push_back({name, static_cast<std::uint16_t>(code), unit});
    }

    // The WS request has a one-byte length: three command bytes plus two bytes per channel.
    if (result.channels.empty() || result.channels.size() > 126) {
        throw std::runtime_error("Enable between 1 and 126 WS channels in config.json");
    }
    std::sort(result.channels.begin(), result.channels.end(), [](const Channel& left, const Channel& right) {
        return left.code < right.code;
    });
    return result;
}
