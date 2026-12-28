#include "weatherSensor.h"
#include <QCoreApplication>
#include <QDir>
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
        sensor.db = std::make_unique<DB>("test.db", 2000);
        sensor.channels.push_back({"humidity", 200, "%"});
        sensor.clock.start();
        sensor.csIdleTimer.setInterval(2000);
        QString output;
        QObject::connect(&sensor, &WeatherSensor::message, [&](const QString& s){ output += s; });

        const QByteArray cs = QByteArray("0 ").repeated(24) + "12";
        CHECK(cs.size() == 50);
        const auto ws = QByteArray::fromHex("011001f001700a022f1000010500c800102a03000004");
        sensor.consumeWS(ws.left(8));
        sensor.consumeWS(ws.mid(8));
        sensor.consumeCS(cs.left(10));
        sensor.flushCSBuffer(true);
        sensor.consumeCS(cs.mid(10) + "\r\n");
        sensor.consumeCS(cs + cs + "\n");
        sensor.consumeWS(ws);
        sensor.consumeCS("bad\r\n" + cs + "\r\n");
        sensor.consumeCS(cs);
        sensor.flushCSBuffer(true);
        sensor.flushMessages();
        CHECK(output.contains("humidity=42 %") && output.count("temperature=12") == 5);

        sensor.db->saveWSData({{"humidity","88","%"}}, "late", 100000);
        sensor.saveCSV();
        const auto files = QDir().entryList({"*.csv"});
        CHECK(files.size() == 1);
        QFile csv(files.first());
        CHECK(csv.open(QIODevice::ReadOnly));
        const auto data = csv.readAll();
        CHECK(data.count('\n') == 7 && data.count("42 %") == 2 && data.contains("cs_datetime,ws_datetime"));
        csv.close();
        sensor.db.reset();
        {
            SQLite::Database db("test.db", SQLITE_OPEN_READONLY);
            CHECK(db.execAndGet("SELECT count(*) FROM cs_sensor").getInt() == 5);
            CHECK(db.execAndGet("SELECT count(*) FROM ws_sensor WHERE name='old' AND datetime IS NULL").getInt() == 1);
            CHECK(db.execAndGet("SELECT count(DISTINCT cs_id) FROM ws_sensor WHERE length(datetime)=23").getInt() == 2);
            CHECK(db.execAndGet("SELECT count(*) FROM ws_sensor WHERE datetime='late' AND cs_id IS NULL").getInt() == 1);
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
