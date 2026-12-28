#pragma once

#include <SQLiteCpp/SQLiteCpp.h>
#include <optional>
#include <vector>

#include "weatherData.h"

class DB
{
public:
    using Id = std::int64_t;

    struct WSBatch
    {
        Id firstRow;
        Id lastRow;
    };

    explicit DB(const std::string& path, int syncWindowMs);

    Id saveCSData(const CSData& data, Id tick);
    struct ExportRow {
        std::optional<Id> csId;
        std::optional<WSBatch> wsBatch;
        std::string wsDatetime;
    };
    std::optional<ExportRow> nextRow(Id& cursor);
    WSBatch saveWSData(const std::vector<WSData>& data, const std::string& datetime, Id tick);
    CSData getCSData(Id id);
    std::vector<WSData> getWSData(WSBatch batch);

private:
    Id match(const char* sql, Id tick);
    SQLite::Database db;
    int windowMs;
};
