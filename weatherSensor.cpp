#include "weatherSensor.h"

#include "appConfig.h"

#include <QDateTime>
#include <QDir>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

constexpr uint8_t SOH = 0x01;
constexpr uint8_t STX = 0x02;
constexpr uint8_t ETX = 0x03;
constexpr uint8_t EOT = 0x04;
constexpr int WS_MIN_PAYLOAD = 3;
constexpr int WS_FRAME_OVERHEAD = 12;
constexpr int CS_MAX_BUFFER_SIZE = 4096;
constexpr int CS_LEGACY_FRAME_SIZE = 50;

template <typename T>
bool parseInteger(std::string_view token, T& value)
{
    if (!token.empty() && token.front() == '+') {
        token.remove_prefix(1);
        if (token.empty() || token.front() == '-') {
            return false;
        }
    }
    const char* first = token.data();
    const char* last = token.data() + token.size();
    const auto result = std::from_chars(first, last, value);
    return result.ec == std::errc{} && result.ptr == last;
}

bool parseFloat(std::string_view token, float& value)
{
    std::string text(token.data(), token.size());
    char* end = nullptr;
    errno = 0;
    const float parsed = std::strtof(text.c_str(), &end);
    if (errno != 0 || end == text.c_str() || end != text.c_str() + text.size() || !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

std::vector<std::string_view> splitFields(const uint8_t* data, std::size_t size)
{
    std::vector<std::string_view> fields;
    fields.reserve(32);

    const char* text = reinterpret_cast<const char*>(data);
    std::size_t pos = 0;

    while (pos < size) {
        while (pos < size && std::isspace(static_cast<unsigned char>(text[pos]))) {
            ++pos;
        }

        const std::size_t start = pos;
        while (pos < size && !std::isspace(static_cast<unsigned char>(text[pos]))) {
            ++pos;
        }

        if (start < pos) {
            fields.emplace_back(text + start, pos - start);
        }
    }

    return fields;
}

uint64_t readLittleEndian(const uint8_t* data, std::size_t size)
{
    uint64_t value = 0;
    const std::size_t bytes = std::min<std::size_t>(size, sizeof(value));
    for (std::size_t i = 0; i < bytes; ++i) {
        value |= static_cast<uint64_t>(data[i]) << (8 * i);
    }
    return value;
}

const char* precipitationType(int code)
{
    switch (code) {
    case 0:
        return "No precipitation";
    case 40:
        return "unspecified precipitation";
    case 60:
        return "rain";
    case 70:
        return "snow";
    case 67:
        return "freezing rain";
    case 69:
        return "sleet";
    case 90:
        return "hail";
    default:
        return "";
    }
}

std::string synopDescription(int code)
{
    switch (code) {
    case 0:
        return "No significant weather observed";
    case 4:
        return "Haze or smoke, or dust in suspension in the air, visibility equal to, or greater than, 1 km";
    case 5:
        return "Haze or smoke, or dust in suspension in the air, visibility less than 1 km";
    case 10:
        return "Mist";
    case 20:
        return "Fog";
    case 21:
        return "PRECIPITATION";
    case 22:
        return "Drizzle (not freezing) or snow grains";
    case 23:
        return "Rain (not freezing)";
    case 24:
        return "Snow";
    case 25:
        return "Freezing drizzle or freezing rain";
    case 30:
        return "FOG";
    case 35:
        return "Fog, depositing rime";
    case 40:
        return "PRECIPITATION";
    case 51:
        return "Drizzle, not freezing, slight";
    case 52:
        return "Drizzle, not freezing, moderate";
    case 53:
        return "Drizzle, not freezing, heavy";
    case 54:
        return "Drizzle, freezing, slight";
    case 55:
        return "Drizzle, freezing, moderate";
    case 56:
        return "Drizzle, freezing, heavy";
    case 57:
        return "Drizzle and rain, slight";
    case 58:
        return "Drizzle and rain, moderate or heavy";
    case 61:
        return "Rain, not freezing, slight";
    case 62:
        return "Rain, not freezing, moderate";
    case 63:
        return "Rain, not freezing, heavy";
    case 64:
        return "Rain, freezing, slight";
    case 65:
        return "Rain, freezing, moderate";
    case 66:
        return "Rain, freezing, heavy";
    case 67:
        return "Rain (or drizzle) and snow, slight";
    case 68:
        return "Rain (or drizzle) and snow, moderate or heavy";
    case 71:
        return "Snow, slight";
    case 72:
        return "Snow, moderate";
    case 73:
        return "Snow, heavy";
    default:
        return std::to_string(code);
    }
}

std::string csvEscape(const std::string& value)
{
    const bool needsQuotes = value.find_first_of(",\"\r\n") != std::string::npos;
    if (!needsQuotes) {
        return value;
    }

    std::string escaped;
    escaped.reserve(value.size() + 2);
    escaped.push_back('"');
    for (char ch : value) {
        if (ch == '"') {
            escaped.push_back('"');
        }
        escaped.push_back(ch);
    }
    escaped.push_back('"');
    return escaped;
}

std::string parseWSValue(const uint8_t* data, std::size_t size, uint8_t type)
{
    const auto requireBytes = [data, size](std::size_t required) {
        if (size < required) {
            throw std::runtime_error("WS value is shorter than its declared type");
        }
        return readLittleEndian(data, required);
    };

    switch (type) {
    case 0x10:
        return std::to_string(static_cast<unsigned int>(requireBytes(1)));
    case 0x11:
        return std::to_string(static_cast<int>(static_cast<int8_t>(requireBytes(1))));
    case 0x12:
        return std::to_string(static_cast<unsigned int>(static_cast<uint16_t>(requireBytes(2))));
    case 0x13:
        return std::to_string(static_cast<int>(static_cast<int16_t>(requireBytes(2))));
    case 0x14:
        return std::to_string(static_cast<uint32_t>(requireBytes(4)));
    case 0x15:
        return std::to_string(static_cast<int32_t>(requireBytes(4)));
    case 0x16: {
        const uint32_t bits = static_cast<uint32_t>(requireBytes(4));
        float value = 0.0f;
        std::memcpy(&value, &bits, sizeof(value));
        return std::to_string(value);
    }
    case 0x17: {
        const uint64_t bits = requireBytes(8);
        double value = 0.0;
        std::memcpy(&value, &bits, sizeof(value));
        return std::to_string(value);
    }
    default:
        throw std::runtime_error("Invalid data format of WS response");
    }
}

QString timestamp()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
}

std::optional<CSData> parseCSFrame(const QByteArray& frame, const std::string& datetime)
{
    const auto fields = splitFields(reinterpret_cast<const uint8_t*>(frame.constData()), frame.size());
    if (fields.size() < 25) {
        return std::nullopt;
    }

    int visibility = 0;
    int intensity = 0;
    int synopCode = 0;
    float temperature = 0.0f;
    if (!parseInteger(fields[4], visibility) || !parseInteger(fields[22], intensity) ||
        !parseInteger(fields[23], synopCode) || !parseFloat(fields[24], temperature)) {
        return std::nullopt;
    }

    return CSData{datetime, visibility, std::string(fields[21]), std::string(fields[5]),
                  intensity, synopDescription(synopCode), temperature};
}

QByteArray makeWSRequest(const std::vector<Channel>& channels)
{
    QByteArray frame;
    const auto appendWord = [&frame](uint16_t word) {
        frame.append(static_cast<char>(word & 0xff));
        frame.append(static_cast<char>(word >> 8));
    };

    frame.append(SOH);
    frame.append('\x10');
    appendWord(0x7001);
    appendWord(0xF001);
    frame.append(static_cast<char>(3 + 2 * channels.size()));
    frame.append(STX);
    frame.append('\x2f');
    frame.append('\x10');
    frame.append(static_cast<char>(channels.size()));
    for (const Channel& channel : channels) {
        appendWord(channel.code);
    }
    frame.append(ETX);

    uint16_t crc = 0xffff;
    for (unsigned char byte : frame) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0x8408u) : (crc >> 1);
        }
    }
    appendWord(crc);
    frame.append(EOT);
    return frame;
}

void openPort(QSerialPort& port, const QString& name, int baudRate)
{
    port.setPortName(name);
    if (!port.setBaudRate(baudRate) || !port.setDataBits(QSerialPort::Data8) ||
        !port.setStopBits(QSerialPort::OneStop) || !port.setParity(QSerialPort::NoParity) ||
        !port.setFlowControl(QSerialPort::NoFlowControl) || !port.open(QIODevice::ReadWrite)) {
        throw std::runtime_error(name.toStdString() + ": " + port.errorString().toStdString());
    }
}

void writeCSVLine(QSaveFile& file, const std::string& line)
{
    const auto length = static_cast<qint64>(line.size());
    if (file.write(line.data(), length) != length) {
        throw std::runtime_error(file.errorString().toStdString());
    }
}

}

WeatherSensor::WeatherSensor(QObject* parent)
    : QObject(parent), wsPort(this), csPort(this), wsRecoveryTimer(this),
      wsResponseTimer(this), csIdleTimer(this), logTimer(this)
{
    logTimer.setSingleShot(true);
    logTimer.setInterval(100);
    connect(&logTimer, &QTimer::timeout, this, &WeatherSensor::flushMessages);
    connect(&wsPort, &QSerialPort::readyRead, this, &WeatherSensor::readWS);
    connect(&csPort, &QSerialPort::readyRead, this, &WeatherSensor::readCS);
    connect(&wsPort, &QSerialPort::errorOccurred, this, [this](auto error) {
        handlePortError(wsPort, error);
    }, Qt::QueuedConnection);
    connect(&csPort, &QSerialPort::errorOccurred, this, [this](auto error) {
        handlePortError(csPort, error);
    }, Qt::QueuedConnection);

    wsResponseTimer.setSingleShot(true);
    wsResponseTimer.setTimerType(Qt::PreciseTimer);
    connect(&wsResponseTimer, &QTimer::timeout, this, &WeatherSensor::onWSTimeout);
    wsRecoveryTimer.setSingleShot(true);
    wsRecoveryTimer.setTimerType(Qt::PreciseTimer);
    connect(&wsRecoveryTimer, &QTimer::timeout, this, &WeatherSensor::requestWS);

    csIdleTimer.setSingleShot(true);
    connect(&csIdleTimer, &QTimer::timeout, this, [this] {
        flushCSBuffer(true);
    });
}

void WeatherSensor::report(const QString& text)
{
    if (logLines.size() >= 1000) logLines.removeFirst();
    logLines.append(text);
    if (!logTimer.isActive()) logTimer.start();
}

void WeatherSensor::flushMessages()
{
    logTimer.stop();
    if (!logLines.isEmpty()) {
        emit message(logLines.join('\n'));
        logLines.clear();
    }
}

bool WeatherSensor::isRunning() const
{
    return running;
}

void WeatherSensor::start()
{
    if (running) {
        return;
    }

    try {
        // Retry any previous export before replacing its database connection or columns.
        saveCSV();
        const AppConfig config = AppConfig::load();
        wsRequest = makeWSRequest(config.channels);
        openPort(wsPort, config.wsPort, 19200);
        openPort(csPort, config.csPort, 38400);
        db = std::make_unique<DB>(config.databasePath.toStdString());
        resetWS();
        channels = config.channels;

        wsResponseTimer.setInterval(config.timeoutMs);
        wsRecoveryTimer.setInterval(config.timeoutMs);
        csIdleTimer.setInterval(config.timeoutMs);
        running = true;
        emit runningChanged(true);
        report(tr("Reading WS on %1 and CS on %2. DB: %3")
                         .arg(config.wsPort, config.csPort, config.databasePath));
    } catch (const std::exception& error) {
        if (wsPort.isOpen()) {
            wsPort.close();
        }
        if (csPort.isOpen()) {
            csPort.close();
        }
        emit runningChanged(false);
        report(tr("Start failed: %1").arg(QString::fromUtf8(error.what())));
    }
}

void WeatherSensor::stop()
{
    if (running) {
        running = false; // Drain buffered frames without starting another request.
        if (wsPort.isOpen()) readWS();
        if (csPort.isOpen()) readCS();
        flushCSBuffer(false);
        resetWS();
        csIdleTimer.stop();
        if (wsPort.isOpen()) {
            wsPort.close();
        }
        if (csPort.isOpen()) {
            csPort.close();
        }
        wsBuffer.clear();
        csBuffer.clear();
        discardCSFrame = false;
        report(tr("Sensor collection stopped."));
    }

    try {
        saveCSV();
        db.reset();
    } catch (const std::exception& error) {
        report(tr("CSV save failed: %1").arg(QString::fromUtf8(error.what())));
    }
    flushMessages();
    emit runningChanged(false);
}

void WeatherSensor::handlePortError(QSerialPort& port, QSerialPort::SerialPortError error)
{
    if (!running || !port.isOpen() || port.error() != error ||
        (error != QSerialPort::ResourceError && error != QSerialPort::ReadError &&
         error != QSerialPort::WriteError && error != QSerialPort::DeviceNotFoundError)) {
        return;
    }

    report(tr("%1: %2").arg(port.portName(), port.errorString()));
    port.close();
    if (&port == &wsPort) {
        resetWS();
    } else {
        csIdleTimer.stop();
        flushCSBuffer(false);
        csBuffer.clear();
        discardCSFrame = false;
    }
    if (!wsPort.isOpen() && !csPort.isOpen()) {
        stop();
    }
}

void WeatherSensor::resetWS()
{
    wsResponseTimer.stop();
    wsRecoveryTimer.stop();
    wsBuffer.clear();
    activeCS.reset();
    requestCursor = 0;
}

void WeatherSensor::onWSTimeout()
{
    if (!activeCS) return;
    report(tr("WS timeout for CS %1.").arg(static_cast<qlonglong>(*activeCS)));
    wsResponseTimer.stop();
    activeCS.reset();
    wsBuffer.clear();
    // The device does not echo our database ID. Discard late bytes until the line is quiet.
    wsRecoveryTimer.start();
}

void WeatherSensor::requestWS()
{
    if (!running || !wsOutput->isOpen() || activeCS || wsRecoveryTimer.isActive()) return;

    // Reuse the session export index as a FIFO, without retaining a growing RAM queue.
    try {
        if (!db->nextRow(requestCursor)) return;
    } catch (const std::exception& error) {
        report(tr("CS request queue failed: %1").arg(QString::fromUtf8(error.what())));
        return;
    }
    wsBuffer.clear();
    if (wsPort.isOpen()) wsPort.readAll(); // Unsolicited bytes predate this request.
    if (wsOutput->write(wsRequest) != wsRequest.size()) {
        report(tr("WS request for CS %1 failed: %2")
                   .arg(static_cast<qlonglong>(requestCursor)).arg(wsOutput->errorString()));
        wsRecoveryTimer.start();
        return;
    }
    activeCS = requestCursor;
    wsResponseTimer.start();
}

void WeatherSensor::readWS()
{
    consumeWS(wsPort.readAll());
}

void WeatherSensor::consumeWS(const QByteArray& received)
{
    if (received.isEmpty()) return;
    if (!activeCS) {
        if (wsRecoveryTimer.isActive()) wsRecoveryTimer.start();
        return;
    }
    wsBuffer += received;
    while (true) {
        const auto start = wsBuffer.indexOf(SOH);
        if (start < 0) {
            wsBuffer.clear();
            return;
        }
        wsBuffer.remove(0, start);
        if (wsBuffer.size() < 8) {
            return;
        }

        const auto payloadLength = static_cast<uint8_t>(wsBuffer.at(6));
        const int frameSize = WS_FRAME_OVERHEAD + payloadLength;
        if (payloadLength < WS_MIN_PAYLOAD || wsBuffer.at(7) != STX) {
            wsBuffer.remove(0, 1);
            continue;
        }
        if (wsBuffer.size() < frameSize) {
            return;
        }
        if (wsBuffer.at(frameSize - 4) != ETX || wsBuffer.at(frameSize - 1) != EOT) {
            wsBuffer.remove(0, 1);
            continue;
        }

        // Ignore request echoes and unrelated commands. Only one response can
        // belong to this request, even when readyRead contains several frames.
        if (wsBuffer.at(8) != '\x2f' || wsBuffer.left(frameSize) == wsRequest) {
            wsBuffer.remove(0, frameSize);
            continue;
        }
        const DB::Id csId = *activeCS;
        activeCS.reset();
        wsResponseTimer.stop();
        try {
            processWSFrame(reinterpret_cast<const uint8_t*>(wsBuffer.constData()), csId);
        } catch (const std::exception& error) {
            report(tr("WS frame for CS %1 failed: %2")
                       .arg(static_cast<qlonglong>(csId)).arg(QString::fromUtf8(error.what())));
        }
        wsBuffer.clear();
        requestWS();
        return;
    }
}

void WeatherSensor::processWSFrame(const uint8_t* data, DB::Id csId)
{
    const auto datetime = timestamp();
    if (data[10] != 0) {
        throw std::runtime_error("Unexpected response status");
    }
    const std::size_t payloadEnd = 8 + data[6];
    std::size_t pos = 11;
    if (pos == payloadEnd) {
        return;
    }

    const int valueCount = data[pos++];
    std::vector<WSData> rows;
    rows.reserve(valueCount);
    for (int i = 0; i < valueCount; ++i) {
        if (pos >= payloadEnd) {
            throw std::runtime_error("Missing WS channel record");
        }
        const std::size_t length = data[pos++];
        if (length < 3 || pos + length > payloadEnd || (length == 3 && data[pos] == 0)) {
            throw std::runtime_error("Invalid WS channel value length");
        }

        const uint8_t* value = data + pos;
        const auto code = static_cast<uint16_t>(value[1] | (value[2] << 8));
        const auto channel = std::lower_bound(channels.begin(), channels.end(), code,
            [](const Channel& item, uint16_t code) { return item.code < code; });

        if (channel != channels.end() && channel->code == code) {
            std::string parsed = value[0] == 0 ? parseWSValue(value + 4, length - 4, value[3]) : "NULL";
            int precipitationCode = 0;
            if (code == 700 && parseInteger(parsed, precipitationCode)) {
                const char* description = precipitationType(precipitationCode);
                if (*description) {
                    parsed = description;
                }
            }
            rows.push_back({channel->name, std::move(parsed), channel->unit});
        }
        pos += length;
    }
    if (rows.empty()) {
        return;
    }

    QStringList values;
    for (const auto& row : rows) {
        values << QString::fromStdString(row.name + "=" + row.value + " " + row.unit).trimmed();
    }
    report(datetime + " WS  " + values.join(" | "));
    db->saveWSData(rows, datetime.toStdString(), csId);
    hasSamples = true;
}

void WeatherSensor::readCS()
{
    consumeCS(csPort.readAll());
}

void WeatherSensor::consumeCS(const QByteArray& received)
{
    if (received.isEmpty()) return;
    csTime = timestamp();
    for (char ch : received) {
        if (ch == '\n' || ch == '\r' || ch == STX || ch == ETX) {
            flushCSBuffer(false);
        } else if (!discardCSFrame) {
            csBuffer.append(ch);
            // Drain complete fixed-width records even when the stream never goes idle.
            if (csBuffer.size() == 2 * CS_LEGACY_FRAME_SIZE &&
                parseCSFrame(csBuffer.left(CS_LEGACY_FRAME_SIZE), {}) &&
                parseCSFrame(csBuffer.mid(CS_LEGACY_FRAME_SIZE), {})) {
                flushCSBuffer(false);
            }
            if (csBuffer.size() > CS_MAX_BUFFER_SIZE) {
                csBuffer.clear();
                discardCSFrame = true;
                report(tr("CS frame exceeds %1 bytes.").arg(CS_MAX_BUFFER_SIZE));
            }
        }
    }
    if (discardCSFrame || !csBuffer.isEmpty()) csIdleTimer.start();
    else csIdleTimer.stop();
}

void WeatherSensor::flushCSBuffer(bool endedByIdle)
{
    discardCSFrame = false;
    if (csBuffer.isEmpty()) return;

    const auto datetime = csTime.toStdString();
    while (!csBuffer.isEmpty()) {
        const auto fields = splitFields(reinterpret_cast<const uint8_t*>(csBuffer.constData()), csBuffer.size());
        if (fields.empty()) {
            csBuffer.clear();
            break;
        }
        int length = static_cast<int>(csBuffer.size());
        // Legacy records can arrive concatenated without CR/LF, including a partial tail.
        if (length >= 2 * CS_LEGACY_FRAME_SIZE && fields.size() >= 49 &&
            parseCSFrame(csBuffer.left(CS_LEGACY_FRAME_SIZE), datetime)) {
            length = CS_LEGACY_FRAME_SIZE;
        } else if (fields.size() >= 50) {
            length = static_cast<int>(fields[25].data() - csBuffer.constData());
        } else if (endedByIdle && length > CS_LEGACY_FRAME_SIZE && fields.size() > 25 &&
                   parseCSFrame(csBuffer.left(CS_LEGACY_FRAME_SIZE), datetime)) {
            length = CS_LEGACY_FRAME_SIZE;
        }
        auto row = parseCSFrame(csBuffer.left(length), datetime);
        if (!row && endedByIdle && fields.size() < 25) return;
        csBuffer.remove(0, length);
        if (!row) {
            report(tr("Invalid CS frame (%1 bytes).").arg(length));
            continue;
        }
        report(csTime + QString::fromStdString(" CS  visibility=" + std::to_string(row->visibility) +
            " " + row->unit + " | particles=" + row->particleCount +
            " | intensity=" + std::to_string(row->intensity) + " | SYNOP=" + row->synopCode +
            " | temperature=") + QString::number(row->temperature) + QStringLiteral(" \u00b0C"));
        try {
            db->saveCSData(*row);
            hasSamples = true;
            requestWS();
        } catch (const std::exception& error) {
            report(tr("CS save failed: %1").arg(QString::fromUtf8(error.what())));
        }
    }
}

void WeatherSensor::saveCSV()
{
    if (!hasSamples) {
        return;
    }

    const QString filename = QDate::currentDate().toString(QStringLiteral("yyyyMMdd")) +
        QStringLiteral("_") + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".csv");
    const QString path = QDir::current().absoluteFilePath(filename);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        throw std::runtime_error(file.errorString().toStdString());
    }

    std::string header = "date,visi,cs_unit,particle_count,intensity,synop_code,cs_tmp";
    for (const Channel& channel : channels) {
        header += "," + csvEscape(channel.name);
    }
    writeCSVLine(file, header + ",cs_datetime,ws_datetime\n");

    DB::Id cursor = 0;
    while (const auto item = db->nextRow(cursor)) {
        const auto& record = *item;
        const CSData cs = db->getCSData(record.csId);
        std::string line = csvEscape(cs.datetime) + "," + std::to_string(cs.visibility) + "," +
            csvEscape(cs.unit) + "," + csvEscape(cs.particleCount) + "," +
            std::to_string(cs.intensity) + "," + csvEscape(cs.synopCode) + "," +
            std::to_string(cs.temperature);

        const auto wsRows = record.wsBatch ? db->getWSData(*record.wsBatch) : std::vector<WSData>{};
        for (const Channel& channel : channels) {
            line += ',';
            const auto row = std::find_if(wsRows.begin(), wsRows.end(), [&channel](const WSData& value) {
                return value.name == channel.name && value.unit == channel.unit;
            });
            if (row != wsRows.end()) {
                line += csvEscape(row->unit.empty() ? row->value : row->value + " " + row->unit);
            }
        }
        writeCSVLine(file, line + "," + csvEscape(cs.datetime) + "," + csvEscape(record.wsDatetime) + "\n");
    }

    if (!file.commit()) {
        throw std::runtime_error(file.errorString().toStdString());
    }
    hasSamples = false;
    report(tr("CSV saved: %1").arg(path));
}
