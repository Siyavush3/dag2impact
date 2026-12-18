// SPDX-License-Identifier: MIT
// Small text helpers: globs, SQL statements, word search.
#pragma once

#include <string>
#include <vector>

namespace imp {

// * matches any text (also '/'), ? one character. Case-insensitive.
bool globMatch(const std::string& pattern, const std::string& text);

// A pattern with * or ? is a glob over the whole text; otherwise a substring.
bool matchesAny(const std::string& text, const std::vector<std::string>& patterns);

// CODEOWNERS / gitignore style path pattern: "/dags/", "*.sql", "docs/**", "sql/marts/*".
bool pathPatternMatch(const std::string& pattern, const std::string& path);

struct SqlPiece {
    std::string text;   // the statement without comments, spaces collapsed, lower case (strings kept)
    std::string clean;  // the same with the original case
    std::string first;  // first two keywords in upper case, for example "CREATE TABLE", "ALTER TABLE", "INSERT INTO"
    int line = 1;       // line where the statement starts
    size_t offset = 0;  // byte offset in the file
    std::string raw;    // as written (with comments)
};

// Splits SQL text into statements at ';' outside strings, comments and dollar quotes.
std::vector<SqlPiece> splitSql(const std::string& text);

// True for statements that only describe a schema: CREATE TABLE without AS SELECT,
// ALTER TABLE, DROP TABLE, CREATE INDEX, COMMENT ON, RENAME TABLE, TRUNCATE.
bool isSchemaStatement(const SqlPiece& p);

// The SQL text without schema statements, comments and formatting: two texts that
// differ only in DDL or in layout give the same result.
std::string logicFingerprint(const std::string& sqlText);

// Lines (1-based) where `word` appears as a whole identifier (case-insensitive).
std::vector<int> findWord(const std::string& text, const std::string& word, size_t maxHits = 5);

// The line `line` (1-based) of the text, trimmed.
std::string lineAt(const std::string& text, int line);

}  // namespace imp
