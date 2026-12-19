// SPDX-License-Identifier: MIT
// Reports of an analysis: Markdown (pull request comment), JSON, HTML.
#pragma once

#include <string>

#include "history.hpp"
#include "impact.hpp"

namespace imp {

struct ReportOptions {
    std::string lang = "en";  // en, ru
    std::string base = "base";  // how the states are named in the report
    std::string head = "head";
    std::string version;
    int maxTree = 200;  // the most nodes in the blast radius tree
};

// "column `amount` dropped", "`status`: Enum8(...) → String" ...
std::string describeChange(const Change& c, const std::string& lang);
// The notes of changes and broken links in the language of the report.
std::string explain(const std::string& englishNote, const std::string& lang);
std::string levelText(Level l, const std::string& lang);  // Breaking / Ломает ...
const char* levelEmoji(Level l);                          // 🔴 🟡 🟢
// The level of an entity's own changes; for a node reached from upstream, the level that reached it.
Level ownLevel(const Analysis& a, const Impacted& im);

// How the object of a change is named in a table: the table or DAG, "SQL" for a SQL file, the
// file name for a parameter of DAG code.
std::string changeObject(const Analysis& a, const Change& c);
std::string roleText(const std::string& role, const std::string& lang);
std::string brokenText(const BrokenLink& b, const Analysis& a, const std::string& lang);

// Recalculated columns grouped by table, in the order of the first hop.
struct RecalcTable {
    std::string table;  // entity id
    int hop = 0;
    bool allRows = false;  // the rows change: every column may change
    bool final = false;    // a final mart
    std::vector<std::string> columns;
    std::vector<std::string> via;  // table.column it is computed from
    std::vector<const Recalc*> items;
};
std::vector<RecalcTable> recalcByTable(const Analysis& a);

std::string renderMarkdown(const Analysis& a, const ReportOptions& opt);
std::string renderJsonReport(const Analysis& a, const ReportOptions& opt);
// theme: auto (follows the browser), light, dark. full = false: without the title and
// the summary (for the app, which shows them itself). svg: draw the blast radius (browsers only).
std::string renderHtml(const Analysis& a, const ReportOptions& opt, const std::string& theme = "auto", bool full = true,
                       bool svg = true);

// The history of a branch: a table of commits, the changes of each one, the life of each object.
std::string renderHistoryMarkdown(const HistoryResult& h, const ReportOptions& opt);
std::string renderHistoryJson(const HistoryResult& h, const ReportOptions& opt);
std::string renderHistoryHtml(const HistoryResult& h, const ReportOptions& opt, const std::string& theme = "auto",
                              bool full = true);

}  // namespace imp
