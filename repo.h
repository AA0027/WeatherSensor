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
    WSBatch saveWSData(const std::vector<WSData>& data, std::optional<Id> csId);
    CSData getCSData(Id id);
    std::vector<WSData> getWSData(WSBatch batch);

private:
    SQLite::Database db;
};
