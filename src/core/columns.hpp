// SPDX-License-Identifier: MIT
// Column level logic of SQL that writes tables: how each column of a target table is
// computed, which rows are taken, and which source columns it is built from.
#pragma once

#include <map>
#include <string>
#include <vector>

namespace imp {

// A column of a source table that an expression reads.
struct ColumnRef {
    std::vector<std::string> tables;  // candidate source tables (more than one for an unqualified name in a join)
    std::string column;               // "*" for every column (SELECT *, count())
};

struct OutputColumn {
    std::string name;     // lower case
    std::string expr;      // as written in the SELECT
    std::string resolved;  // with the columns of CTEs and subqueries put in
    std::string key;       // normalized resolved expression, for comparison
    std::vector<ColumnRef> refs;
    std::vector<std::string> params;  // template parameters used: params.x, var.value.x, {NAME}
};

// One statement that writes a table: INSERT ... SELECT, CREATE TABLE ... AS SELECT,
// CREATE [MATERIALIZED] VIEW ... AS SELECT.
struct WriteQuery {
    std::string target;   // table name as written (schema.table)
    std::string file;     // path:line
    std::vector<std::string> sources;    // tables read (CTEs and subqueries resolved)
    std::vector<OutputColumn> columns;   // in order
    bool positional = false;             // INSERT without a column list: names come from the SELECT
    std::vector<std::string> starFrom;   // SELECT * / t.*: every column of these tables is passed on
    // The rows: FROM and JOIN structure, WHERE, GROUP BY, HAVING, QUALIFY, DISTINCT, LIMIT.
    std::map<std::string, std::string> clauses;  // clause name -> text as written
    std::string rowKey;                          // normalized, for comparison
    std::vector<ColumnRef> rowRefs;              // columns used by the row clauses
    std::vector<std::string> rowParams;
};

// Parses every writing statement of the SQL text. `file` and `line0` locate the text
// (line0 is the line of the first character, for SQL inside Python code).
std::vector<WriteQuery> parseWrites(const std::string& sql, const std::string& file, int line0 = 1);

// Normalized expression: lower case outside strings, no spaces around punctuation,
// table aliases removed (o.amount -> amount).
std::string normalizeExpr(const std::string& expr);

// Template parameters in a text: params.x, var.value.x, var.json.x, macros, {{ x }}.
std::vector<std::string> templateParams(const std::string& text);

}  // namespace imp
