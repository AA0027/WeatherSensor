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

    explicit DB(const std::string& path);

    Id saveCSData(const CSData& data);
    struct ExportRow {
        Id csId;
        std::optional<WSBatch> wsBatch;
        std::string wsDatetime;
    };
    std::optional<ExportRow> nextRow(Id& cursor);
    WSBatch saveWSData(const std::vector<WSData>& data, const std::string& datetime, Id csId);
    CSData getCSData(Id id);
    std::vector<WSData> getWSData(WSBatch batch);

private:
    SQLite::Database db;
};
