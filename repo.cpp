#include "repo.h"

#include <stdexcept>
#include <sqlite3.h>

DB::DB(const std::string& path, int syncWindowMs)
    : db(path, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, 200), windowMs(syncWindowMs)
{
    db.exec("PRAGMA foreign_keys = ON;");
    db.exec("CREATE TABLE IF NOT EXISTS cs_sensor("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "datetime TEXT,"
            "visi INTEGER,"
            "particle_count TEXT,"
            "unit TEXT,"
            "intensity INTEGER,"
            "synop_code TEXT,"
            "temp REAL);");

    db.exec("CREATE TABLE IF NOT EXISTS ws_sensor("
            "datetime TEXT,"
            "cs_id INTEGER,"
            "name TEXT,"
            "value TEXT,"
            "unit TEXT,"
            "FOREIGN KEY(cs_id) REFERENCES cs_sensor(id));");
    if (!db.execAndGet("SELECT count(*) FROM pragma_table_info('ws_sensor') WHERE name='datetime'").getInt()) {
        db.exec("ALTER TABLE ws_sensor ADD COLUMN datetime TEXT");
    }

    // Session-only export index. SQLite can spill it to disk during long runs.
    db.exec("PRAGMA temp_store = FILE");
    db.exec("CREATE TEMP TABLE samples(id INTEGER PRIMARY KEY, tick INTEGER, cs INTEGER UNIQUE, "
            "first_ws INTEGER, last_ws INTEGER, ws_time TEXT)");
    db.exec("CREATE INDEX temp.wait_cs ON samples(tick) WHERE cs IS NULL");
    db.exec("CREATE INDEX temp.wait_ws ON samples(tick) WHERE first_ws IS NULL");
}

DB::Id DB::match(const char* sql, Id tick)
{
    SQLite::Statement query(db, sql);
    query.bind(1, tick - windowMs);
    query.bind(2, tick + windowMs);
    query.bind(3, tick);
    return query.executeStep() ? query.getColumn(0).getInt64() : 0;
}

std::optional<DB::ExportRow> DB::nextRow(Id& cursor)
{
    SQLite::Statement query(db, "SELECT id,cs,first_ws,last_ws,ws_time FROM samples "
                                "WHERE id > ? ORDER BY id LIMIT 1");
    query.bind(1, cursor);
    if (!query.executeStep()) return std::nullopt;
    cursor = query.getColumn(0).getInt64();
    ExportRow row;
    if (!query.isColumnNull(1)) row.csId = query.getColumn(1).getInt64();
    if (!query.isColumnNull(2)) {
        row.wsBatch = WSBatch{query.getColumn(2).getInt64(), query.getColumn(3).getInt64()};
        row.wsDatetime = query.getColumn(4).getText();
    }
    return row;
}

DB::Id DB::saveCSData(const CSData& data, Id tick)
{
    SQLite::Transaction transaction(db);
    SQLite::Statement query(db, "INSERT INTO cs_sensor "
        "(datetime, visi, particle_count, unit, intensity, synop_code, temp) "
        "VALUES (?, ?, ?, ?, ?, ?, ?)");

    query.bind(1, data.datetime.c_str());
    query.bind(2, data.visibility);
    query.bind(3, data.particleCount.c_str());
    query.bind(4, data.unit.c_str());
    query.bind(5, data.intensity);
    query.bind(6, data.synopCode.c_str());
    query.bind(7, data.temperature);
    query.exec();
    const Id id = db.getLastInsertRowid();
    const Id pending = match("SELECT id FROM samples WHERE cs IS NULL AND tick BETWEEN ? AND ? "
                             "ORDER BY abs(tick - ?),id DESC LIMIT 1", tick);
    if (pending) {
        SQLite::Statement link(db, "UPDATE ws_sensor SET cs_id=? WHERE rowid BETWEEN "
                                   "(SELECT first_ws FROM samples WHERE id=?2) AND "
                                   "(SELECT last_ws FROM samples WHERE id=?2)");
        link.bind(1, id);
        link.bind(2, pending);
        link.exec();
    }
    SQLite::Statement sample(db, pending ? "UPDATE samples SET cs=? WHERE id=?" :
                                           "INSERT INTO samples(cs,tick) VALUES(?,?)");
    sample.bind(1, id);
    sample.bind(2, pending ? pending : tick);
    sample.exec();
    transaction.commit();
    return id;
}

DB::WSBatch DB::saveWSData(const std::vector<WSData>& data, const std::string& datetime, Id tick)
{
    if (data.empty()) {
        throw std::invalid_argument("Cannot save an empty WS batch");
    }

    SQLite::Transaction transaction(db);
    const Id csId = match("SELECT cs FROM samples WHERE first_ws IS NULL AND tick BETWEEN ? AND ? "
                          "ORDER BY abs(tick - ?),id DESC LIMIT 1", tick);
    SQLite::Statement query(db, "INSERT INTO ws_sensor (cs_id, name, value, unit, datetime) "
                                "VALUES (?, ?, ?, ?, ?)");
    query.bind(5, datetime.c_str());

    if (csId) {
        query.bind(1, csId);
    } else {
        query.bind(1);
    }

    // SQLite holds the write lock for the batch, so other connections cannot insert between its rows.
    WSBatch batch{};
    for (std::size_t index = 0; index < data.size(); ++index) {
        const auto& item = data[index];
        query.bind(2, item.name.c_str());
        query.bind(3, item.value.c_str());
        query.bind(4, item.unit.c_str());
        query.exec();
        batch.lastRow = db.getLastInsertRowid();
        if (index == 0) {
            batch.firstRow = batch.lastRow;
        }
        query.reset();
    }

    SQLite::Statement sample(db, csId ?
        "UPDATE samples SET first_ws=?,last_ws=?,ws_time=? WHERE cs=?" :
        "INSERT INTO samples(first_ws,last_ws,ws_time,tick) VALUES(?,?,?,?)");
    sample.bind(1, batch.firstRow);
    sample.bind(2, batch.lastRow);
    sample.bind(3, datetime.c_str());
    sample.bind(4, csId ? csId : tick);
    sample.exec();
    transaction.commit();
    return batch;
}

CSData DB::getCSData(Id id)
{
    SQLite::Statement query(db, "SELECT datetime, visi, particle_count, unit, intensity, synop_code, temp "
                                 "FROM cs_sensor WHERE id = ?");
    query.bind(1, id);

    if (!query.executeStep()) {
        throw std::runtime_error("Missing CS row: " + std::to_string(id));
    }

    return {query.getColumn(0).getText(), query.getColumn(1).getInt(),
            query.getColumn(2).getText(), query.getColumn(3).getText(),
            query.getColumn(4).getInt(), query.getColumn(5).getText(),
            query.getColumn(6).getDouble()};
}

std::vector<WSData> DB::getWSData(WSBatch batch)
{
    SQLite::Statement query(db, "SELECT name, value, unit FROM ws_sensor WHERE rowid BETWEEN ? AND ? ORDER BY rowid");
    query.bind(1, batch.firstRow);
    query.bind(2, batch.lastRow);

    std::vector<WSData> rows;
    while (query.executeStep()) {
        rows.push_back({query.getColumn(0).getText(), query.getColumn(1).getText(),
                        query.getColumn(2).getText()});
    }
    return rows;
}
