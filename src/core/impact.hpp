// SPDX-License-Identifier: MIT
// The blast radius of a change: what changed between base and head, and what is downstream of it.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "app.hpp"
#include "diff.hpp"
#include "graph.hpp"
#include "pipeline.hpp"
#include "schema.hpp"
#include "snapshot.hpp"

namespace imp {

// A table, a DAG or another data node (Kafka topic, S3, dataset) of the dependency graph.
struct Entity {
    std::string id;     // tbl:dm.orders, dag:load_orders, ...
    std::string kind;   // table, dag, other
    std::string label;  // dm.orders, load_orders
    std::string role;   // tables: source, intermediate, final, temp (empty if not in the graph)
    std::string schedule;
    std::string variant;  // other: kafka, s3, dataset ...
    std::vector<std::string> files;  // relative paths where it is defined, written or run
    bool inBase = false, inHead = false;
};

struct Impacted {
    std::string id;
    int hop = 0;           // 0 = changed itself
    std::string via;       // the entity it was reached from (empty for hop 0)
    Level level = Level::Safe;  // the highest level of the changes that reach it
    std::vector<std::string> causes;  // ids of the changed entities that reach it
};

struct ColumnUse {
    std::string file;  // path:line
    std::string text;  // the line
};

struct BrokenLink {
    std::string table;    // entity id of the table
    std::string reason;   // dropped, renamed, not_written, column, value
    std::string column;   // for "column" and "value"
    std::string detail;   // new name for renamed tables and columns; the removed value
    std::vector<std::string> readers;  // entity ids that still read the table
    std::vector<ColumnUse> uses;       // for "column": lines that still mention it
};

// A column whose values will be computed differently in head (hop 0: changed itself),
// or every row of a table (column empty).
struct Recalc {
    std::string table;   // entity id
    std::string column;  // empty: the rows change, so every column may change
    int hop = 0;
    std::string via;     // table.column it is computed from (empty for hop 0)
    std::string expr;    // how it is computed in head
    std::string file;    // path:line of the query in head
    std::vector<size_t> causes;  // indexes of the changes that reach it
};

struct Reviewer {
    std::string owner;                 // @team or a name
    std::vector<std::string> reasons;  // entity labels or file paths
};

struct ImpactOptions {
    d2d::Mode mode = d2d::Mode::All;
    dq::Dialect dialect = dq::Dialect::Unknown;
    int maxDepth = 0;  // 0 = no limit
    std::string ownersText;  // owners.yml given with --owners (else found in the head)
    std::string ownersPath;
};

struct Analysis {
    std::vector<Change> changes;
    std::map<std::string, Entity> entities;
    std::vector<Impacted> impacted;  // by hop, then name
    std::vector<BrokenLink> broken;
    std::vector<Reviewer> reviewers;
    std::vector<Recalc> recalc;  // by hop, then table and column
    std::map<std::string, std::vector<std::string>> ownersOf;  // entity id or "file:path" -> owners
    Level verdict = Level::Safe;
    std::vector<std::string> changedFiles;  // relative paths that differ
    std::vector<std::string> warnings;
    int baseTables = 0, headTables = 0, baseDags = 0, headDags = 0;
    // Edges of the head graph between impacted entities (and readers of broken links).
    std::vector<std::pair<std::string, std::string>> impactEdges;
    // The dependency graph of head (dag2drawio pages), for the diagram.
    std::vector<d2d::Graph> headPages;

    const Impacted* impact(const std::string& id) const;
    const Entity* entity(const std::string& id) const;
    std::string label(const std::string& id) const;
    // Counts for the summary.
    int count(Level l) const;
    int affectedFinals() const;
    int affectedDags() const;
    // Tables with recalculated columns or rows, and how many of them are final marts.
    int recalcTables() const;
    int recalcFinals() const;
};

// The entity a node of a dag2drawio page belongs to: tables and DAGs themselves, tasks
// and task groups their DAG. Empty for schema containers and queries.
std::string entityOfNode(const d2d::Graph& g, const d2d::Node& n);

Analysis analyze(const Snapshot& base, const Snapshot& head, const ImpactOptions& opt,
                 const d2d::LogFn& log = nullptr);

}  // namespace imp
