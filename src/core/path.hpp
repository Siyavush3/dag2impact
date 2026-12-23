// SPDX-License-Identifier: MIT
// The path of a change: from the merge request through the changed files and the tables
// and DAGs of the graph down to the final marts, laid out in columns from left to right.
#pragma once

#include <string>
#include <vector>

#include "impact.hpp"

namespace imp {

// One line of a card. tone: 0 plain, 1 safe, 2 warning, 3 breaking, 4 muted.
struct PathLine {
    std::string text;
    int tone = 0;
};

struct PathNode {
    std::string id;     // "mr", "file:<path>" or the entity id (tbl:..., dag:...)
    std::string kind;   // mr, file, table, dag, other
    std::string title;  // dm.orders, load_orders, dags/sql/dm_orders.sql
    std::string sub;    // "final mart", "DAG · 0 3 * * *", "3 changes"
    // changed: changed by the MR; fails: will fail at run time (a broken link reaches it);
    // reached: downstream of a change; mr: the merge request itself; file: a changed file.
    std::string state;
    Level level = Level::Safe;  // own level for changed nodes, the level that reaches the others
    bool final = false;         // a final mart
    int hop = -1;               // distance from the nearest change (-1: the MR or a file)
    std::vector<PathLine> lines;
    std::vector<std::string> owners;
    std::vector<std::string> files;  // where it is defined (for the details)
    // Layout: column and position (pixels).
    int layer = 0;
    double x = 0, y = 0, w = 0, h = 0;
};

struct PathEdge {
    int from = 0, to = 0;  // node indexes
    std::string kind;      // change (MR -> file -> object), flow (the graph), broken (a broken link)
    Level level = Level::Safe;
};

struct PathGraph {
    std::vector<PathNode> nodes;
    std::vector<PathEdge> edges;
    double width = 0, height = 0;

    int index(const std::string& id) const;  // -1 if absent
};

struct PathOptions {
    size_t maxLines = 4;    // lines on a card; the rest become "+N more"
    bool files = true;      // a column of changed files between the MR and the objects
    bool safeSeeds = true;  // keep changes that are safe and reach nothing
};

// Card size used by the layout (the renderers draw in these boxes).
constexpr double kPathCardWidth = 236;
constexpr double kPathHeader = 44;  // title and subtitle
constexpr double kPathLine = 16;
constexpr double kPathColumnGap = 74;
constexpr double kPathRowGap = 16;

PathGraph impactPath(const Analysis& a, const std::string& lang, const PathOptions& opt = PathOptions());

// Marks the nodes and edges on the paths through node `i`: everything upstream of it up to the MR,
// and everything downstream of it.
void pathThrough(const PathGraph& g, int i, std::vector<char>& nodes, std::vector<char>& edges);

// The way from the MR to node `i` through the worst edges (the MR first, `i` last).
std::vector<int> pathTo(const PathGraph& g, int i);

// One chain per final mart (or per last node when no mart is reached), from the MR to it, through
// the worst way: the one with the highest level. Ordered by level, then by name.
std::vector<std::vector<int>> pathChains(const PathGraph& g, size_t max = 20);

// Markdown: a Mermaid flowchart (GitHub and GitLab draw it in comments).
std::string renderMermaid(const PathGraph& g, const std::string& lang);
// SVG of the graph. interactive: a click on a card highlights its path (needs JavaScript).
// dark: colors for a dark page; "auto" follows prefers-color-scheme.
std::string renderPathSvg(const PathGraph& g, const std::string& lang, const std::string& theme, bool interactive);

}  // namespace imp
