// SPDX-License-Identifier: MIT
// What changed between base and head: schema, SQL logic, DAGs.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "schema.hpp"

namespace imp {

enum class Level { Safe = 0, Warning = 1, Breaking = 2 };

const char* levelName(Level l);  // safe, warning, breaking
bool parseLevel(const std::string& text, Level& l);

enum class ChangeKind {
    // Schema
    TableAdded,
    TableDropped,
    TableRenamed,
    ColumnAdded,
    ColumnDropped,
    ColumnRenamed,
    TypeChanged,
    NullableRemoved,   // a NULL value is no longer allowed (NOT NULL added, Nullable removed)
    NullableAdded,     // NULL values may appear (NOT NULL removed, Nullable added)
    EnumValuesRemoved,
    EnumValuesAdded,
    OrderByChanged,
    PartitionByChanged,
    PrimaryKeyChanged,
    DistributedByChanged,
    UniqueKeyChanged,
    CheckChanged,
    EngineChanged,
    CommentChanged,
    // Code
    SqlLogicChanged,  // a SQL file changed beyond its DDL and formatting
    SqlFileAdded,
    SqlFileRemoved,
    DagAdded,
    DagRemoved,
    DagChanged,        // the DAG code changed
    ScheduleChanged,
    TableNoLongerWritten,  // a table that the base pipeline wrote is not written in head
    // Data
    ColumnLogicChanged,  // a column of a written table is computed differently (or no longer / now filled)
    RowSetChanged,       // other rows are taken: FROM / JOIN, WHERE, GROUP BY, HAVING, DISTINCT, LIMIT
    ParamChanged,        // a constant or a params entry of DAG code that the SQL uses
};

struct Change {
    Level level = Level::Safe;
    ChangeKind kind = ChangeKind::TableAdded;
    std::string object;   // node id of the entity: "tbl:dm.orders", "dag:load_orders" or "file:path"
    std::string table;    // display name of the table, if any
    std::string column;   // column, if any
    std::string before;   // old value (type, expression, schedule ...)
    std::string after;    // new value
    std::string note;     // extra detail in English (for example "probably renamed to x")
    std::string file;     // "path:line" in head (or base for removed things)
};

struct SchemaDiff {
    std::vector<Change> changes;
};

// Compares two schemas.
SchemaDiff diffSchemas(const Schema& base, const Schema& head);

// How a column type change is classified.
Level typeChangeLevel(const dq::Column& before, const dq::Column& after, dq::Dialect dialect, std::string& note);

// Normalized type text for comparison: lower case, no spaces.
std::string normType(const std::string& type);

// Table node id used for a table key: "tbl:" + key.
inline std::string tableId(const std::string& key) { return "tbl:" + key; }

Level maxLevel(const std::vector<Change>& changes);

}  // namespace imp
