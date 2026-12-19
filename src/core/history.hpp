// SPDX-License-Identifier: MIT
// The history of a branch: every commit compared with the one before it.
#pragma once

#include <string>
#include <vector>

#include "impact.hpp"
#include "snapshot.hpp"

namespace imp {

struct HistoryOptions {
    std::string repo;
    std::string range = "HEAD";  // a branch, a tag, a commit or a range (v1.0..main)
    int maxCommits = 50;         // the latest N first-parent commits; 0 = all
    std::vector<std::string> excludes;
    ImpactOptions impact;
};

struct HistoryStep {
    GitCommit commit;
    bool analyzed = false;          // false: no SQL, Python or owner file changed
    std::vector<std::string> files;  // the SQL, Python and owner files that changed
    Analysis analysis;              // without the graph pages, to keep memory low
};

struct HistoryResult {
    std::string repo, range;
    std::vector<HistoryStep> steps;  // oldest first
    std::vector<std::string> warnings;

    int count(Level l) const;   // changes of this level in all steps
    int stepsWith(Level l) const;  // steps whose verdict is this level (with changes)
};

// An event in the life of a table, a column or a DAG: a change of one step.
struct HistoryEvent {
    size_t step = 0;
    size_t change = 0;
};

// Changes grouped by object, oldest first: "dm.orders", "dm.orders.amount", "DAG load_orders",
// "file.py: params.x". Objects are sorted by name.
std::vector<std::pair<std::string, std::vector<HistoryEvent>>> historyTimeline(const HistoryResult& h);

using HistoryProgress = std::function<void(size_t done, size_t total)>;

// Reads the commits and analyzes each one against its first parent. Only the files that
// changed are read for each commit. Returns false and sets `error` if git fails.
bool analyzeHistory(const HistoryOptions& opt, HistoryResult& out, std::string& error, const d2d::LogFn& log = nullptr,
                    const HistoryProgress& progress = nullptr);

}  // namespace imp
