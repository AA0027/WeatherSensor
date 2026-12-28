#include "weatherSensor.h"
#include <QCoreApplication>
#include <QDir>
#include <QBuffer>
#include <QFile>
#include <QTemporaryDir>
#include <sqlite3.h>
#include <stdexcept>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

class SensorTest
{
public:
    static void run()
    {
        QTemporaryDir temp;
        const auto previous = QDir::currentPath();
        CHECK(temp.isValid() && QDir::setCurrent(temp.path()));
        {
            SQLite::Database old("test.db", SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
            old.exec("CREATE TABLE ws_sensor(cs_id INTEGER,name TEXT,value TEXT,unit TEXT)");
            old.exec("INSERT INTO ws_sensor(name) VALUES('old')");
        }
        WeatherSensor sensor;
        sensor.db = std::make_unique<DB>("test.db");
        sensor.channels.push_back({"humidity", 200, "%"});
        QBuffer wire;
        CHECK(wire.open(QIODevice::WriteOnly));
        sensor.wsOutput = &wire;
        sensor.wsRequest = "poll";
        sensor.running = true;
        sensor.wsResponseTimer.setInterval(2000);
        sensor.wsRecoveryTimer.setInterval(2000);
        sensor.csIdleTimer.setInterval(2000);
        QString output;
        QObject::connect(&sensor, &WeatherSensor::message, [&](const QString& s){ output += s; });

        const QByteArray cs = QByteArray("0 ").repeated(24) + "12";
        CHECK(cs.size() == 50);
        const auto ws = QByteArray::fromHex("011001f001700a022f1000010500c800102a03000004");
        sensor.consumeWS(ws);
        sensor.consumeCS("bad\r\n");
        sensor.consumeCS(cs.left(10));
        sensor.flushCSBuffer(true);
        CHECK(wire.data().isEmpty());
        sensor.consumeCS(cs.mid(10) + "\r\n");
        CHECK(wire.data() == "poll" && sensor.activeCS == 1);
        sensor.consumeWS(ws.left(8));
        sensor.consumeCS(cs + cs + "\n");
        CHECK(wire.data() == "poll" && sensor.activeCS == 1);
        sensor.consumeWS(ws.mid(8) + ws); // duplicate must not satisfy the next request
        CHECK(wire.data() == "pollpoll" && sensor.activeCS == 2);
        sensor.consumeWS(ws.left(6));
        sensor.onWSTimeout();
        sensor.consumeWS(ws); // late response
        CHECK(!sensor.activeCS && sensor.wsRecoveryTimer.isActive());
        sensor.wsRecoveryTimer.stop();
        sensor.requestWS();
        CHECK(wire.data() == "pollpollpoll" && sensor.activeCS == 3);
        auto third = ws;
        third[17] = 43;
        sensor.consumeWS(third);
        CHECK(!sensor.activeCS);
        sensor.consumeWS(ws);
        sensor.consumeCS(cs);
        sensor.flushCSBuffer(true);
        CHECK(wire.data() == "pollpollpollpoll" && sensor.activeCS == 4);
        sensor.consumeCS(cs + "\n");
        sensor.stop();
        CHECK(!sensor.activeCS && !sensor.wsResponseTimer.isActive());
        CHECK(wire.data() == "pollpollpollpoll");
        CHECK(output.contains("humidity=42 %") && output.count("temperature=12") == 5);

        const auto files = QDir().entryList({"*.csv"});
        CHECK(files.size() == 1);
        QFile csv(files.first());
        CHECK(csv.open(QIODevice::ReadOnly));
        const auto lines = csv.readAll().split('\n');
        CHECK(lines.size() == 7 && lines[0].contains("cs_datetime,ws_datetime"));
        CHECK(lines[1].contains("42 %") && lines[2].endsWith(",") && lines[3].contains("43 %"));
        csv.close();
        {
            SQLite::Database db("test.db", SQLITE_OPEN_READONLY);
            CHECK(db.execAndGet("SELECT count(*) FROM cs_sensor").getInt() == 5);
            CHECK(db.execAndGet("SELECT count(*) FROM ws_sensor WHERE name='old' AND datetime IS NULL").getInt() == 1);
            CHECK(db.execAndGet("SELECT count(*) FROM ws_sensor").getInt() == 3);
            CHECK(db.execAndGet("SELECT count(*) FROM ws_sensor WHERE cs_id=1 AND value='42'").getInt() == 1);
            CHECK(db.execAndGet("SELECT count(*) FROM ws_sensor WHERE cs_id=3 AND value='43'").getInt() == 1);
        }
        CHECK(QDir::setCurrent(previous));
    }
};

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
        SensorTest::run();
    } catch (const std::exception& error) {
        qCritical("%s", error.what());
        return 1;
    }
}
