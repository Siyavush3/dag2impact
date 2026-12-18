// SPDX-License-Identifier: MIT
// Tables of one project state: CREATE TABLE from all SQL files, then the
// ALTER / DROP / RENAME statements of migrations applied in file order.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "ddl.hpp"
#include "snapshot.hpp"

namespace imp {

struct Schema {
    std::map<std::string, dq::Table> tables;  // by dq::Table::key()
    // Columns declared with DEFAULT / MATERIALIZED (table key -> lower case column names).
    std::map<std::string, std::set<std::string>> defaults;
    // Tables dropped by DROP TABLE in this state (key -> "file:line").
    std::map<std::string, std::string> dropped;
    // Renamed tables (old key -> new key), from RENAME TABLE / ALTER TABLE ... RENAME TO.
    std::map<std::string, std::string> renamed;
    // Renamed columns (table key -> old name -> new name).
    std::map<std::string, std::map<std::string, std::string>> renamedColumns;
    // Where columns were added or changed by ALTER TABLE (table key -> column key -> "file:line").
    std::map<std::string, std::map<std::string, std::string>> columnWhere;
    std::vector<std::string> warnings;

    const dq::Table* find(const std::string& key) const;
    bool hasDefault(const std::string& tableKey, const std::string& column) const;
};

Schema buildSchema(const Snapshot& s, dq::Dialect hint = dq::Dialect::Unknown);

// Lower case column name without quotes.
std::string columnKey(const std::string& name);

}  // namespace imp
