// SPDX-License-Identifier: MIT
#include "impact.hpp"

#include <cctype>

#include <algorithm>
#include <deque>

#include "columns.hpp"
#include "data.hpp"
#include "python.hpp"
#include "sql.hpp"
#include "textutil.hpp"
#include "util.hpp"

namespace imp {

using d2d::EdgeKind;
using d2d::Graph;
using d2d::Node;
using d2d::NodeKind;
using d2d::endsWith;
using d2d::startsWith;
using d2d::toLower;
using d2d::trim;

const Impacted* Analysis::impact(const std::string& id) const {
    for (const auto& i : impacted) {
        if (i.id == id) return &i;
    }
    return nullptr;
}

const Entity* Analysis::entity(const std::string& id) const {
    auto it = entities.find(id);
    return it == entities.end() ? nullptr : &it->second;
}

std::string Analysis::label(const std::string& id) const {
    if (const Entity* e = entity(id)) return e->label;
    size_t colon = id.find(':');
    return colon == std::string::npos ? id : id.substr(colon + 1);
}

int Analysis::count(Level l) const {
    int n = 0;
    for (const auto& c : changes) n += c.level == l;
    return n;
}

int Analysis::affectedFinals() const {
    int n = 0;
    for (const auto& i : impacted) {
        const Entity* e = entity(i.id);
        n += e && e->kind == "table" && e->role == "final";
    }
    return n;
}

int Analysis::recalcTables() const {
    std::set<std::string> t;
    for (const auto& r : recalc) t.insert(r.table);
    return static_cast<int>(t.size());
}

int Analysis::recalcFinals() const {
    std::set<std::string> t;
    for (const auto& r : recalc) {
        const Entity* e = entity(r.table);
        if (e && e->role == "final") t.insert(r.table);
    }
    return static_cast<int>(t.size());
}

int Analysis::affectedDags() const {
    int n = 0;
    for (const auto& i : impacted) {
        const Entity* e = entity(i.id);
        n += e && e->kind == "dag";
    }
    return n;
}

namespace {

std::string stripLine(const std::string& fileLine) {
    size_t colon = fileLine.rfind(':');
    if (colon == std::string::npos || colon + 1 >= fileLine.size()) return fileLine;
    for (size_t i = colon + 1; i < fileLine.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(fileLine[i]))) return fileLine;
    }
    return fileLine.substr(0, colon);
}

std::string baseName(const std::string& path) {
    size_t s = path.rfind('/');
    return s == std::string::npos ? path : path.substr(s + 1);
}

// `import x.st`, `from x.st import y` or `from x import st`.
bool importsModule(const std::string& text, const std::string& st) {
    for (const auto& raw : d2d::split(text, '\n')) {
        std::string l = trim(raw);
        if (!startsWith(l, "import ") && !startsWith(l, "from ")) continue;
        if (!findWord(l, st, 1).empty()) return true;
    }
    return false;
}

std::string stem(const std::string& path) {
    std::string b = baseName(path);
    size_t dot = b.rfind('.');
    return dot == std::string::npos ? b : b.substr(0, dot);
}

// Technical copies that pipelines create next to a table (x_tmp, x_tmp_local ...): the table itself.
// Values that DAG code passes to SQL: top level constants (NAME = literal) and the
// entries of params={...} dictionaries ("params.key"). name -> (value, line).
std::map<std::string, std::pair<std::string, int>> pythonParams(const std::string& text) {
    std::map<std::string, std::pair<std::string, int>> r;
    auto lines = d2d::split(text, '\n');
    for (size_t n = 0; n < lines.size(); ++n) {
        const std::string& l = lines[n];
        if (l.empty() || !(std::isalpha(static_cast<unsigned char>(l[0])) || l[0] == '_')) continue;
        size_t eq = l.find('=');
        if (eq == std::string::npos || eq + 1 >= l.size() || l[eq + 1] == '=') continue;
        std::string name = trim(l.substr(0, eq));
        if (name.empty() || name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos)
            continue;
        std::string value = trim(l.substr(eq + 1));
        size_t hash = value.find("  #");
        if (hash != std::string::npos) value = trim(value.substr(0, hash));
        bool literal = !value.empty() && (std::isdigit(static_cast<unsigned char>(value[0])) || value[0] == '-' ||
                                          value[0] == '"' || value[0] == '\'' || value[0] == '[' || value[0] == '(' ||
                                          value[0] == '{' || value == "True" || value == "False" ||
                                          startsWith(value, "timedelta(") || startsWith(value, "f\"") ||
                                          startsWith(value, "f'"));
        if (literal) r[name] = {value, static_cast<int>(n + 1)};
    }
    size_t pos = 0;
    while ((pos = text.find("params", pos)) != std::string::npos) {
        size_t i = pos + 6;
        pos = i;
        if (pos > 6 && (std::isalnum(static_cast<unsigned char>(text[pos - 7])) || text[pos - 7] == '_')) continue;
        while (i < text.size() && (text[i] == ' ' || text[i] == '=' || text[i] == ':')) ++i;
        if (i >= text.size() || text[i] != '{') continue;
        int depth = 0;
        size_t e = i;
        for (; e < text.size(); ++e) {
            if (text[e] == '{') ++depth;
            else if (text[e] == '}' && --depth == 0) break;
        }
        std::string body = text.substr(i + 1, e > i ? e - i - 1 : 0);
        int line0 = 1;
        for (size_t k = 0; k < i; ++k) line0 += text[k] == '\n';
        // 'key': value pairs at the top level.
        int d = 0;
        size_t start = 0;
        for (size_t k = 0; k <= body.size(); ++k) {
            char c = k < body.size() ? body[k] : ',';
            if (c == '(' || c == '[' || c == '{') ++d;
            else if (c == ')' || c == ']' || c == '}') --d;
            if (c != ',' || d != 0) continue;
            std::string item = trim(body.substr(start, k - start));
            int line = line0;
            for (size_t m = 0; m < start && m < body.size(); ++m) line += body[m] == '\n';
            start = k + 1;
            size_t colon = item.find(':');
            if (colon == std::string::npos || item.size() < 3 || (item[0] != '"' && item[0] != '\'')) continue;
            std::string key = trim(item.substr(0, colon));
            key = key.substr(1, key.size() >= 2 ? key.size() - 2 : 0);
            std::string value = d2d::replaceAll(trim(item.substr(colon + 1)), "\n", " ");
            if (!key.empty()) r["params." + key] = {value, line + (item.empty() ? 0 : 0)};
        }
        pos = e;
    }
    return r;
}

std::string techBase(const std::string& key) {
    static const char* const suffixes[] = {"_tmp_local", "_temp_local", "_tmp_dist", "_tmp", "_temp", "_local",
                                           "_new",       "_old",        "_bak",     "_backup"};
    for (const char* s : suffixes) {
        if (endsWith(key, s) && key.size() > std::string(s).size()) return key.substr(0, key.size() - std::string(s).size());
    }
    return key;
}

struct GraphIndex {
    std::map<std::string, std::set<std::string>> out, in;
    std::map<std::string, std::set<std::string>> tasks;  // dag id -> task labels
};

class EntityBuilder {
public:
    EntityBuilder(std::map<std::string, Entity>& entities, bool head) : entities_(entities), head_(head) {}

    void add(const std::vector<Graph>& pages, const dq::PipelineInfo& info, GraphIndex& gi) {
        for (const auto& g : pages) {
            for (const auto& n : g.nodes()) {
                std::string id = entityOf(g, n);
                if (id.empty()) continue;
                Entity& e = get(id, n, g);
                for (const auto& f : n.files) addFile(e, stripLine(f));
                if (n.kind == NodeKind::Task) gi.tasks[id].insert(n.label);
            }
            for (const auto& ed : g.edges()) {
                const Node* a = g.find(ed.from);
                const Node* b = g.find(ed.to);
                if (!a || !b) continue;
                std::string ea = entityOf(g, *a), eb = entityOf(g, *b);
                if (ea.empty() || eb.empty() || ea == eb) continue;
                gi.out[ea].insert(eb);
                gi.in[eb].insert(ea);
            }
        }
        for (auto& kv : entities_) {
            Entity& e = kv.second;
            if (e.kind == "table") {
                std::string key = e.id.substr(4);
                std::string role = info.role(key);
                if (!role.empty() && (head_ || e.role.empty())) e.role = role;
            } else if (e.kind == "dag") {
                auto d = info.dags.find(e.id);
                if (d != info.dags.end() && (head_ || e.schedule.empty())) e.schedule = d->second.schedule;
            }
        }
    }

    static std::string entityOf(const Graph& g, const Node& n) {
        switch (n.kind) {
            case NodeKind::Table:
            case NodeKind::View:
                if (startsWith(n.id, "tbl:")) return "tbl:" + dq::tableKey(n.id.substr(4));
                return {};
            case NodeKind::Dag:
            case NodeKind::Pipeline: return n.id;
            case NodeKind::Task:
            case NodeKind::Group: {
                const Node* p = &n;
                for (int guard = 0; p && guard < 50; ++guard) {
                    if (p->kind == NodeKind::Dag) return p->id;
                    p = p->parent.empty() ? nullptr : g.find(p->parent);
                }
                return {};
            }
            case NodeKind::External:
            case NodeKind::Dataset: return n.id;
            default: return {};
        }
    }

private:
    std::map<std::string, Entity>& entities_;
    bool head_;

    static void addFile(Entity& e, const std::string& f) {
        if (!f.empty() && std::find(e.files.begin(), e.files.end(), f) == e.files.end()) e.files.push_back(f);
    }

    Entity& get(const std::string& id, const Node& n, const Graph& g) {
        Entity& e = entities_[id];
        if (e.id.empty()) {
            e.id = id;
            if (startsWith(id, "tbl:")) {
                e.kind = "table";
                e.label = n.id.substr(4);
            } else if (startsWith(id, "dag:")) {
                e.kind = "dag";
                const Node* dn = n.kind == NodeKind::Dag || n.kind == NodeKind::Pipeline ? &n : g.find(id);
                e.label = dn ? dn->label : id.substr(4);
            } else {
                e.kind = "other";
                e.label = n.label;
                e.variant = n.variant.empty() ? d2d::kindName(n.kind) : n.variant;
            }
        }
        if (e.kind == "dag" && (n.kind == NodeKind::Dag || n.kind == NodeKind::Pipeline) && !n.label.empty())
            e.label = n.label;
        (head_ ? e.inHead : e.inBase) = true;
        return e;
    }
};

struct OwnerRule {
    std::string pattern;
    std::vector<std::string> owners;
    enum { Table, Dag, Path } kind = Table;
};

void parseOwnersYaml(const std::string& text, std::vector<OwnerRule>& rules, std::vector<std::string>& warnings,
                     const std::string& path) {
    dq::Value v;
    std::string error;
    if (!dq::parseYaml(text, v, error)) {
        warnings.push_back(path + ": " + error);
        return;
    }
    const dq::Value* root = v.get("owners") ? v.get("owners") : &v;
    if (!root->isMap()) return;
    for (const auto& kv : root->keys) {
        OwnerRule r;
        r.pattern = trim(kv.first);
        r.owners = kv.second.strings();
        if (startsWith(toLower(r.pattern), "dag:")) {
            r.kind = OwnerRule::Dag;
            r.pattern = r.pattern.substr(4);
        } else if (startsWith(toLower(r.pattern), "path:")) {
            r.kind = OwnerRule::Path;
            r.pattern = trim(r.pattern.substr(5));
        } else if (r.pattern.find('/') != std::string::npos) {
            r.kind = OwnerRule::Path;
        } else if (startsWith(toLower(r.pattern), "table:")) {
            r.pattern = trim(r.pattern.substr(6));
        }
        if (!r.owners.empty()) rules.push_back(std::move(r));
    }
}

void parseCodeowners(const std::string& text, std::vector<OwnerRule>& rules) {
    for (const auto& line0 : d2d::split(text, '\n')) {
        std::string line = trim(line0);
        if (line.empty() || line[0] == '#' || line[0] == '[') continue;
        std::vector<std::string> parts;
        for (const auto& p : d2d::split(d2d::replaceAll(line, "\t", " "), ' ')) {
            if (!trim(p).empty()) parts.push_back(trim(p));
        }
        if (parts.size() < 2) continue;
        OwnerRule r;
        r.kind = OwnerRule::Path;
        r.pattern = parts[0];
        r.owners.assign(parts.begin() + 1, parts.end());
        rules.push_back(std::move(r));
    }
}

}  // namespace

std::string entityOfNode(const d2d::Graph& g, const d2d::Node& n) { return EntityBuilder::entityOf(g, n); }

Analysis analyze(const Snapshot& base, const Snapshot& head, const ImpactOptions& opt, const d2d::LogFn& log) {
    Analysis a;
    auto say = [&](const std::string& s) {
        if (log) log(s);
    };

    // 1. Graphs and schemas of both states.
    d2d::Options dopt;
    dopt.mode = opt.mode;
    dopt.split = false;
    dopt.flow = true;
    d2d::RunStats bs, hs;
    std::vector<Graph> basePages = d2d::buildGraphs(base.files, dopt, bs);
    std::vector<Graph> headPages = d2d::buildGraphs(head.files, dopt, hs);
    for (const auto& w : hs.warnings) a.warnings.push_back("head: " + w);
    say("base: " + std::to_string(base.files.size()) + " files, " + std::to_string(bs.dags) + " DAGs, " +
        std::to_string(bs.tables) + " tables in the graph");
    say("head: " + std::to_string(head.files.size()) + " files, " + std::to_string(hs.dags) + " DAGs, " +
        std::to_string(hs.tables) + " tables in the graph");
    dq::PipelineInfo binfo, hinfo;
    dq::addGraphs(basePages, binfo);
    dq::addGraphs(headPages, hinfo);
    Schema bschema = buildSchema(base, opt.dialect);
    Schema hschema = buildSchema(head, opt.dialect);
    for (const auto& w : hschema.warnings) a.warnings.push_back("head: " + w);
    say("DDL: " + std::to_string(bschema.tables.size()) + " tables in base, " + std::to_string(hschema.tables.size()) +
        " in head");

    GraphIndex bg, hg;
    EntityBuilder(a.entities, false).add(basePages, binfo, bg);
    EntityBuilder(a.entities, true).add(headPages, hinfo, hg);
    // Tables known only from the DDL.
    auto ddlEntity = [&](const Schema& s, bool isHead) {
        for (const auto& kv : s.tables) {
            Entity& e = a.entities[tableId(kv.first)];
            if (e.id.empty()) {
                e.id = tableId(kv.first);
                e.kind = "table";
                e.label = kv.second.fullName();
            }
            if (std::find(e.files.begin(), e.files.end(), kv.second.file) == e.files.end()) e.files.push_back(kv.second.file);
            (isHead ? e.inHead : e.inBase) = true;
        }
    };
    ddlEntity(bschema, false);
    ddlEntity(hschema, true);
    for (const auto& kv : a.entities) {
        if (kv.second.kind == "table") {
            a.baseTables += kv.second.inBase;
            a.headTables += kv.second.inHead;
        } else if (kv.second.kind == "dag") {
            a.baseDags += kv.second.inBase;
            a.headDags += kv.second.inHead;
        }
    }

    // 2. Schema changes.
    a.changes = diffSchemas(bschema, hschema).changes;

    // 3. Changed files.
    std::set<std::string> paths;
    for (const auto& f : base.files) paths.insert(f.path);
    for (const auto& f : head.files) paths.insert(f.path);
    std::map<std::string, std::vector<size_t>> seeds;  // entity id -> indexes of changes
    auto seed = [&](const std::string& id, size_t change) {
        auto& v = seeds[id];
        if (std::find(v.begin(), v.end(), change) == v.end()) v.push_back(change);
    };
    for (size_t i = 0; i < a.changes.size(); ++i) seed(a.changes[i].object, i);

    auto tableEntity = [&](const std::string& name) -> std::string {
        std::string key = dq::tableKey(name);
        if (a.entities.count(tableId(key))) return tableId(key);
        std::string b = techBase(key);
        if (a.entities.count(tableId(b))) return tableId(b);
        return tableId(key);
    };
    auto writtenBy = [&](const std::string& text) {
        std::set<std::string> ids;
        for (const auto& st : d2d::analyzeSql(text).statements) {
            if (st.definitionOnly || st.targetIsTemp || st.isQuery) continue;
            for (const auto& t : st.targets) ids.insert(tableEntity(t));
        }
        return ids;
    };
    // DAGs whose code is in a file, or whose files mention a SQL file or import a module.
    auto dagsUsing = [&](const std::string& path, bool sqlFile) {
        std::set<std::string> ids;
        std::string bn = baseName(path), st = stem(path);
        for (const auto& kv : a.entities) {
            const Entity& e = kv.second;
            if (e.kind != "dag") continue;
            for (const auto& f : e.files) {
                if (f == path) ids.insert(e.id);
                if (!isPythonPath(f)) continue;
                const d2d::SourceFile* sf = head.find(f);
                if (!sf) sf = base.find(f);
                if (!sf) continue;
                if (sqlFile ? d2d::icontains(sf->text, bn) : importsModule(sf->text, st)) ids.insert(e.id);
            }
        }
        return ids;
    };

    // The DAG files differ only in the lines with the schedule.
    auto dagCodeSameButSchedule = [&](const std::string& id) {
        const Entity* e = a.entity(id);
        if (!e) return false;
        auto strip = [](const std::string& text) {
            std::string r;
            for (const auto& l : d2d::split(text, '\n')) {
                if (l.find("schedule") == std::string::npos) r += trim(l) + "\n";
            }
            return r;
        };
        for (const auto& f : e->files) {
            if (!isPythonPath(f)) continue;
            const d2d::SourceFile* bf = base.find(f);
            const d2d::SourceFile* hf = head.find(f);
            if (!bf || !hf || strip(bf->text) != strip(hf->text)) return false;
        }
        return true;
    };

    // 3a. Column logic of the queries that write tables, in both states.
    struct Writes {
        std::map<std::string, std::vector<WriteQuery>> byTarget;  // entity id -> queries
        std::vector<WriteQuery> all;
    };
    auto pathOf = [](const std::string& fileLine) { return stripLine(fileLine); };
    auto collectWrites = [&](const Snapshot& snap, const Schema& schema) {
        Writes w;
        auto add = [&](std::vector<WriteQuery> qs) {
            for (auto& q : qs) {
                q.target = tableEntity(q.target);
                const dq::Table* t = schema.find(q.target.substr(4));
                if (q.positional && t && q.columns.size() <= t->columns.size()) {
                    for (size_t k = 0; k < q.columns.size(); ++k) q.columns[k].name = columnKey(t->columns[k].name);
                }
                auto mapIds = [&](std::vector<std::string>& v) {
                    for (auto& x : v) x = tableEntity(x);
                };
                mapIds(q.sources);
                mapIds(q.starFrom);
                for (auto& c : q.columns) {
                    for (auto& r : c.refs) mapIds(r.tables);
                }
                for (auto& r : q.rowRefs) mapIds(r.tables);
                w.byTarget[q.target].push_back(q);
                w.all.push_back(q);
            }
        };
        for (const auto& f : snap.files) {
            if (f.isSql) {
                add(parseWrites(f.text, f.path));
            } else if (isPythonPath(f.path) && d2d::looksLikePipelineCode(f.text)) {
                d2d::PyOptions po;
                po.path = f.path;
                d2d::PyAnalysis pa = d2d::analyzePython(f.text, stem(f.path), po);
                for (const auto& dag : pa.dags) {
                    for (const auto& t : dag.tasks) {
                        for (const auto& sql : t.sqlTexts) add(parseWrites(sql, f.path, t.line));
                        for (const auto& sql : t.codeSql) add(parseWrites(sql, f.path, t.line));
                    }
                }
            }
        }
        return w;
    };
    Writes bw = collectWrites(base, bschema), hw = collectWrites(head, hschema);
    std::set<std::string> goneColumns;  // id.column of dropped or renamed columns
    for (const auto& c : a.changes) {
        if (c.kind == ChangeKind::ColumnDropped || c.kind == ChangeKind::ColumnRenamed)
            goneColumns.insert(c.object + "." + toLower(c.column));
    }
    std::set<std::string> explainedFiles;  // SQL files whose logic change is told column by column
    auto shorten = [](std::string s) {
        if (s.size() > 300) s = s.substr(0, 297) + "...";
        return s;
    };
    for (const auto& kv : hw.byTarget) {
        auto bit = bw.byTarget.find(kv.first);
        if (bit == bw.byTarget.end()) continue;
        struct Col {
            std::set<std::string> keys;
            std::vector<std::string> exprs, resolved;
            std::string file;
        };
        auto columnsOf = [](const std::vector<WriteQuery>& qs) {
            std::map<std::string, Col> m;
            for (const auto& q : qs) {
                for (const auto& c : q.columns) {
                    if (c.name.empty() || c.name[0] == '#') continue;
                    Col& x = m[c.name];
                    x.keys.insert(c.key);
                    if (std::find(x.exprs.begin(), x.exprs.end(), c.expr) == x.exprs.end()) x.exprs.push_back(c.expr);
                    if (std::find(x.resolved.begin(), x.resolved.end(), c.resolved) == x.resolved.end())
                        x.resolved.push_back(c.resolved);
                    if (x.file.empty()) x.file = q.file;
                }
            }
            return m;
        };
        auto rowsOf = [](const std::vector<WriteQuery>& qs) {
            std::set<std::string> k;
            for (const auto& q : qs) k.insert(q.rowKey);
            return d2d::join(std::vector<std::string>(k.begin(), k.end()), "|");
        };
        std::map<std::string, Col> bc = columnsOf(bit->second), hc = columnsOf(kv.second);
        const dq::Table* bt = bschema.find(kv.first.substr(4));
        const dq::Table* ht = hschema.find(kv.first.substr(4));
        auto hasColumn = [](const dq::Table* t, const std::string& col) {
            if (!t) return false;
            for (const auto& c : t->columns) {
                if (columnKey(c.name) == col) return true;
            }
            return false;
        };
        bool any = false;
        auto push = [&](Change c) {
            c.object = kv.first;
            c.table = a.label(kv.first);
            c.level = Level::Warning;
            a.changes.push_back(c);
            seed(kv.first, a.changes.size() - 1);
            any = true;
        };
        std::set<std::string> names;
        for (const auto& x : bc) names.insert(x.first);
        for (const auto& x : hc) names.insert(x.first);
        for (const auto& name : names) {
            auto b = bc.find(name);
            auto h = hc.find(name);
            Change c;
            c.kind = ChangeKind::ColumnLogicChanged;
            c.column = name;
            if (b != bc.end() && h != hc.end()) {
                if (b->second.keys == h->second.keys) continue;
                // What was written is the same: the change is in a CTE or a subquery.
                bool same = b->second.exprs == h->second.exprs;
                c.before = shorten(d2d::join(same ? b->second.resolved : b->second.exprs, " ; "));
                c.after = shorten(d2d::join(same ? h->second.resolved : h->second.exprs, " ; "));
                c.file = h->second.file;
            } else if (b != bc.end()) {
                if (goneColumns.count(kv.first + "." + name) || (ht && !hasColumn(ht, name))) continue;
                c.before = shorten(d2d::join(b->second.exprs, " ; "));
                c.note = "no longer filled: gets the default value";
                c.file = kv.second.front().file;
            } else {
                if (!bt || !hasColumn(bt, name)) continue;  // a new column
                c.after = shorten(d2d::join(h->second.exprs, " ; "));
                c.note = "now filled: old rows keep the old values";
                c.file = h->second.file;
            }
            push(c);
        }
        if (rowsOf(bit->second) != rowsOf(kv.second)) {
            Change c;
            c.kind = ChangeKind::RowSetChanged;
            c.file = kv.second.front().file;
            // The clauses that differ, as written.
            const auto& bcl = bit->second.front().clauses;
            const auto& hcl = kv.second.front().clauses;
            std::set<std::string> clauseNames;
            for (const auto& x : bcl) clauseNames.insert(x.first);
            for (const auto& x : hcl) clauseNames.insert(x.first);
            std::vector<std::string> before, after;
            for (const auto& n : clauseNames) {
                auto x = bcl.find(n);
                auto y = hcl.find(n);
                std::string bx = x == bcl.end() ? std::string() : x->second;
                std::string hy = y == hcl.end() ? std::string() : y->second;
                if (normalizeExpr(bx) == normalizeExpr(hy)) continue;
                std::string up = n;
                for (auto& ch : up) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                if (!bx.empty()) before.push_back(up + " " + bx);
                if (!hy.empty()) after.push_back(up + " " + hy);
            }
            if (before.empty() && after.empty()) c.note = "a subquery or a CTE takes other rows";
            c.before = shorten(d2d::join(before, " ; "));
            c.after = shorten(d2d::join(after, " ; "));
            push(c);
        }
        if (any) {
            for (const auto& q : bit->second) explainedFiles.insert(pathOf(q.file));
            for (const auto& q : kv.second) explainedFiles.insert(pathOf(q.file));
        }
    }

    // 3b. Constants and params of DAG code that changed.
    std::vector<std::pair<size_t, std::string>> paramChanges;  // change index, parameter
    for (const auto& p : paths) {
        if (!isPythonPath(p)) continue;
        const d2d::SourceFile* bf = base.find(p);
        const d2d::SourceFile* hf = head.find(p);
        if (!bf || !hf || bf->text == hf->text) continue;
        auto bp = pythonParams(bf->text), hp = pythonParams(hf->text);
        for (const auto& kv : hp) {
            auto it = bp.find(kv.first);
            if (it == bp.end() || it->second.first == kv.second.first) continue;
            const std::string& name = kv.first;
            std::string bare = startsWith(name, "params.") ? name.substr(7) : name;
            // Used by SQL as a template parameter, or by the code of the file itself.
            bool used = false;
            for (const auto& q : hw.all) {
                for (const auto& c : q.columns) {
                    for (const auto& prm : c.params) used |= prm == name || prm == bare;
                }
                for (const auto& prm : q.rowParams) used |= prm == name || prm == bare;
            }
            if (!startsWith(name, "params.")) used |= findWord(hf->text, name, 3).size() > 1;
            if (!used) continue;
            Change c;
            c.kind = ChangeKind::ParamChanged;
            c.level = Level::Warning;
            c.object = "file:" + p;
            c.column = name;
            c.before = shorten(it->second.first);
            c.after = shorten(kv.second.first);
            c.file = p + ":" + std::to_string(kv.second.second);
            std::vector<std::string> users;  // DAGs of the file and the tables whose SQL uses it
            std::set<std::string> userIds;
            for (const auto& id : dagsUsing(p, false)) userIds.insert(id);
            for (const auto& q : hw.all) {
                bool hit = false;
                for (const auto& c2 : q.columns) {
                    for (const auto& prm : c2.params) hit |= prm == name || prm == bare;
                }
                for (const auto& prm : q.rowParams) hit |= prm == name || prm == bare;
                if (hit) userIds.insert(q.target);
            }
            for (const auto& id : userIds) users.push_back(a.label(id));
            c.table = d2d::join(users, ", ");
            a.changes.push_back(c);
            size_t idx = a.changes.size() - 1;
            paramChanges.emplace_back(idx, name);
            for (const auto& id : userIds) seed(id, idx);
            explainedFiles.insert(p);
        }
    }

    std::set<std::string> changedDags;
    for (const auto& p : paths) {
        const d2d::SourceFile* bf = base.find(p);
        const d2d::SourceFile* hf = head.find(p);
        if (bf && hf && bf->text == hf->text) continue;
        a.changedFiles.push_back(p);
        if (isSqlPath(p)) {
            std::string bfp = bf ? logicFingerprint(bf->text) : std::string();
            std::string hfp = hf ? logicFingerprint(hf->text) : std::string();
            if (bfp == hfp) continue;  // only DDL or formatting
            if (bf && hf && explainedFiles.count(p)) continue;  // told column by column
            std::set<std::string> written = writtenBy(hf ? hf->text : bf->text);
            if (bf && hf) {
                for (const auto& id : writtenBy(bf->text)) written.insert(id);
            }
            Change c;
            c.object = "file:" + p;
            c.file = p;
            std::vector<std::string> names;
            for (const auto& id : written) names.push_back(a.label(id));
            c.table = d2d::join(names, ", ");
            if (bf && hf) {
                c.kind = ChangeKind::SqlLogicChanged;
                c.level = Level::Warning;
            } else if (hf) {
                c.kind = ChangeKind::SqlFileAdded;
                bool existing = false;
                for (const auto& id : written) {
                    const Entity* e = a.entity(id);
                    existing |= e && e->inBase;
                }
                c.level = existing ? Level::Warning : Level::Safe;
                if (existing) c.note = "writes tables that already exist";
            } else {
                c.kind = ChangeKind::SqlFileRemoved;
                c.level = Level::Warning;
            }
            if (written.empty() && c.level == Level::Safe) continue;
            a.changes.push_back(c);
            size_t idx = a.changes.size() - 1;
            for (const auto& id : written) seed(id, idx);
            for (const auto& id : dagsUsing(p, true)) seed(id, idx);
        } else if (isPythonPath(p)) {
            for (const auto& id : dagsUsing(p, false)) changedDags.insert(id);
        }
    }

    // 4. DAGs: added, removed, schedule, code.
    std::set<std::string> dagIds;
    for (const auto& kv : a.entities) {
        if (kv.second.kind == "dag") dagIds.insert(kv.first);
    }
    for (const auto& id : dagIds) {
        const Entity& e = a.entities[id];
        auto bd = binfo.dags.find(id);
        auto hd = hinfo.dags.find(id);
        bool inB = e.inBase && bd != binfo.dags.end();
        bool inH = e.inHead && hd != hinfo.dags.end();
        Change c;
        c.object = id;
        c.table = e.label;
        if (e.inHead && !e.inBase) {
            c.kind = ChangeKind::DagAdded;
            c.level = Level::Safe;
            c.after = inH ? hd->second.schedule : std::string();
            c.file = inH ? hd->second.file : (e.files.empty() ? std::string() : e.files[0]);
            a.changes.push_back(c);
            seed(id, a.changes.size() - 1);
            continue;
        }
        if (e.inBase && !e.inHead) {
            c.kind = ChangeKind::DagRemoved;
            c.level = Level::Warning;
            c.before = inB ? bd->second.schedule : std::string();
            c.file = inB ? bd->second.file : (e.files.empty() ? std::string() : e.files[0]);
            a.changes.push_back(c);
            seed(id, a.changes.size() - 1);
            continue;
        }
        if (inB && inH && bd->second.schedule != hd->second.schedule) {
            Change s = c;
            s.kind = ChangeKind::ScheduleChanged;
            s.level = Level::Warning;
            s.before = bd->second.schedule.empty() ? "-" : bd->second.schedule;
            s.after = hd->second.schedule.empty() ? "-" : hd->second.schedule;
            s.file = hd->second.file;
            double pb = dq::schedulePeriodHours(bd->second.schedule), ph = dq::schedulePeriodHours(hd->second.schedule);
            if (pb > 0 && ph > pb) s.note = "runs less often: downstream data gets older";
            else if (pb > 0 && ph > 0 && ph < pb) s.note = "runs more often";
            a.changes.push_back(s);
            seed(id, a.changes.size() - 1);
        }
        if (changedDags.count(id)) {
            Change d = c;
            d.kind = ChangeKind::DagChanged;
            d.level = Level::Warning;
            d.file = inH ? hd->second.file : (e.files.empty() ? std::string() : e.files[0]);
            const auto& tb = bg.tasks[id];
            const auto& th = hg.tasks[id];
            std::vector<std::string> plus, minus;
            for (const auto& t : th) {
                if (!tb.count(t)) plus.push_back(t);
            }
            for (const auto& t : tb) {
                if (!th.count(t)) minus.push_back(t);
            }
            if (!plus.empty()) d.after = "+" + d2d::join(plus, ", +");
            if (!minus.empty()) d.before = "-" + d2d::join(minus, ", -");
            // Tables it writes or reads changed.
            std::vector<std::string> wplus, wminus;
            for (const auto& t : hg.out[id]) {
                if (!bg.out[id].count(t)) wplus.push_back(a.label(t));
            }
            for (const auto& t : bg.out[id]) {
                if (!hg.out[id].count(t)) wminus.push_back(a.label(t));
            }
            if (!wplus.empty()) d.note += "now writes " + d2d::join(wplus, ", ");
            if (!wminus.empty()) d.note += std::string(d.note.empty() ? "" : "; ") + "no longer writes " + d2d::join(wminus, ", ");
            bool scheduleOnly = inB && inH && bd->second.schedule != hd->second.schedule && plus.empty() && minus.empty() &&
                                d.note.empty() && dagCodeSameButSchedule(id);
            if (scheduleOnly) continue;
            // The code change is already told: a column formula, the rows or a parameter.
            bool told = plus.empty() && minus.empty() && d.note.empty() && !e.files.empty();
            for (const auto& f : e.files) told = told && (!isPythonPath(f) || explainedFiles.count(f));
            if (told) continue;
            a.changes.push_back(d);
            seed(id, a.changes.size() - 1);
        }
    }

    // 5. Tables that the base pipeline wrote and head does not.
    std::set<std::string> droppedIds;
    for (const auto& c : a.changes) {
        if (c.kind == ChangeKind::TableDropped || c.kind == ChangeKind::TableRenamed) droppedIds.insert(c.object);
    }
    for (const auto& key : binfo.writtenTables) {
        std::string id = tableId(key);
        if (hinfo.writtenTables.count(key) || droppedIds.count(id)) continue;
        Change c;
        c.object = id;
        c.table = a.label(id);
        c.kind = ChangeKind::TableNoLongerWritten;
        c.level = Level::Warning;
        std::vector<std::string> writers;
        for (const auto* d : binfo.writersOf(key)) writers.push_back(d->name);
        c.before = d2d::join(writers, ", ");
        a.changes.push_back(c);
        seed(id, a.changes.size() - 1);
    }

    // 6. Broken links.
    auto readersOf = [&](const std::string& id) {
        std::vector<std::string> r;
        auto it = hg.out.find(id);
        if (it == hg.out.end()) return r;
        for (const auto& x : it->second) r.push_back(x);
        return r;
    };
    for (const auto& c : a.changes) {
        BrokenLink b;
        b.table = c.object;
        if (c.kind == ChangeKind::TableDropped) b.reason = "dropped";
        else if (c.kind == ChangeKind::TableRenamed) {
            b.reason = "renamed";
            b.detail = c.after;
        } else if (c.kind == ChangeKind::TableNoLongerWritten) b.reason = "not_written";
        else continue;
        b.readers = readersOf(c.object);
        if (!b.readers.empty()) a.broken.push_back(b);
    }
    // Lines of head code that mention the table and `needle` (a column, or a quoted value).
    auto usesOf = [&](const std::string& tableLabel, const std::string& needle, bool quoted) {
        std::vector<ColumnUse> uses;
        std::string shortName = tableLabel.substr(tableLabel.rfind('.') == std::string::npos ? 0 : tableLabel.rfind('.') + 1);
        auto hits = [&](const std::string& text) {
            std::vector<int> lines;
            if (!quoted) return findWord(text, needle, 3);
            size_t pos = 0;
            while ((pos = text.find(needle, pos)) != std::string::npos && lines.size() < 3) {
                int line = 1;
                for (size_t k = 0; k < pos; ++k) line += text[k] == '\n';
                if (lines.empty() || lines.back() != line) lines.push_back(line);
                pos += needle.size();
            }
            return lines;
        };
        std::string schema = tableLabel.size() > shortName.size() ? toLower(tableLabel.substr(0, tableLabel.size() - shortName.size() - 1)) : std::string();
        // The table is named in `text`: with its own schema, or without one.
        auto mentions = [&](const std::string& text) {
            std::string low = toLower(text), sn = toLower(shortName);
            auto ident = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_'; };
            size_t pos = 0;
            while ((pos = low.find(sn, pos)) != std::string::npos) {
                size_t end = pos + sn.size();
                bool word = (pos == 0 || !ident(low[pos - 1])) && (end >= low.size() || !ident(low[end]));
                if (word) {
                    size_t q = pos;
                    while (q > 0 && (low[q - 1] == '"' || low[q - 1] == '`')) --q;
                    if (q == 0 || low[q - 1] != '.') return true;
                    size_t s0 = q - 1;
                    while (s0 > 0 && (low[s0 - 1] == '"' || low[s0 - 1] == '`')) --s0;
                    size_t s1 = s0;
                    while (s1 > 0 && ident(low[s1 - 1])) --s1;
                    if (schema.empty() || low.compare(s1, s0 - s1, schema) == 0) return true;
                }
                pos = end;
            }
            return false;
        };
        for (const auto& f : head.files) {
            if (!mentions(f.text) || hits(f.text).empty()) continue;
            if (f.isSql) {
                for (const auto& p : splitSql(f.text)) {
                    if (isSchemaStatement(p) || !mentions(p.raw)) continue;
                    for (int ln : hits(p.raw)) {
                        int line = p.line + ln - 1;
                        uses.push_back({f.path + ":" + std::to_string(line), lineAt(f.text, line)});
                    }
                }
            } else {
                for (int ln : hits(f.text)) uses.push_back({f.path + ":" + std::to_string(ln), lineAt(f.text, ln)});
            }
            if (uses.size() >= 20) break;
        }
        return uses;
    };
    for (const auto& c : a.changes) {
        const Entity* te = a.entity(c.object);
        std::string full = te ? te->label : c.table;
        if (c.kind == ChangeKind::ColumnDropped || c.kind == ChangeKind::ColumnRenamed) {
            BrokenLink b;
            b.table = c.object;
            b.reason = "column";
            b.column = c.column;
            b.detail = c.kind == ChangeKind::ColumnRenamed ? c.after : std::string();
            b.uses = usesOf(full, c.column, false);
            if (!b.uses.empty()) a.broken.push_back(b);
        } else if (c.kind == ChangeKind::EnumValuesRemoved) {
            for (const auto& v0 : d2d::split(c.before, ',')) {
                std::string v = trim(v0);
                if (v.empty()) continue;
                BrokenLink b;
                b.table = c.object;
                b.reason = "value";
                b.column = c.column;
                b.detail = v;
                b.uses = usesOf(full, "'" + v + "'", true);
                if (!b.uses.empty()) a.broken.push_back(b);
            }
        }
    }

    // 7. Blast radius: breadth-first search down the head graph from every changed entity.
    std::map<std::string, Impacted> reach;
    for (const auto& s : seeds) {
        Level lvl = Level::Safe;
        for (size_t i : s.second) lvl = std::max(lvl, a.changes[i].level);
        std::deque<std::pair<std::string, int>> q;
        std::map<std::string, std::string> via;
        std::set<std::string> seen{s.first};
        q.push_back({s.first, 0});
        while (!q.empty()) {
            auto [id, hop] = q.front();
            q.pop_front();
            Impacted& im = reach[id];
            if (im.id.empty() || hop < im.hop) {
                im.id = id;
                im.hop = hop;
                im.via = hop == 0 ? std::string() : via[id];
            }
            im.level = std::max(im.level, lvl);
            if (std::find(im.causes.begin(), im.causes.end(), s.first) == im.causes.end()) im.causes.push_back(s.first);
            if (opt.maxDepth > 0 && hop >= opt.maxDepth) continue;
            auto it = hg.out.find(id);
            if (it == hg.out.end()) continue;
            for (const auto& nx : it->second) {
                if (!seen.insert(nx).second) continue;
                via[nx] = id;
                q.push_back({nx, hop + 1});
            }
        }
    }
    for (auto& kv : reach) {
        if (startsWith(kv.first, "file:")) continue;
        a.impacted.push_back(kv.second);
    }
    std::sort(a.impacted.begin(), a.impacted.end(), [&](const Impacted& x, const Impacted& y) {
        if (x.hop != y.hop) return x.hop < y.hop;
        return a.label(x.id) < a.label(y.id);
    });

    // 7b. Recalculation: the column lineage of head, down from the changed columns and rows.
    {
        std::map<std::string, size_t> index;  // table \x1f column -> a.recalc
        std::deque<size_t> queue;
        auto addRec = [&](const std::string& table, const std::string& column, int hop, const std::string& via,
                          const std::vector<size_t>& causes, const std::string& expr, const std::string& file) {
            std::string key = table + "\x1f" + column;
            auto it = index.find(key);
            if (it != index.end()) {
                Recalc& r = a.recalc[it->second];
                for (size_t c : causes) {
                    if (std::find(r.causes.begin(), r.causes.end(), c) == r.causes.end()) r.causes.push_back(c);
                }
                return;
            }
            Recalc r;
            r.table = table;
            r.column = column;
            r.hop = hop;
            r.via = via;
            r.expr = shorten(expr);
            r.file = file;
            r.causes = causes;
            a.recalc.push_back(r);
            index[key] = a.recalc.size() - 1;
            queue.push_back(a.recalc.size() - 1);
        };
        for (size_t i = 0; i < a.changes.size(); ++i) {
            const Change& c = a.changes[i];
            if (c.kind == ChangeKind::ColumnLogicChanged) addRec(c.object, c.column, 0, "", {i}, c.after, c.file);
            else if (c.kind == ChangeKind::RowSetChanged) addRec(c.object, "", 0, "", {i}, c.after, c.file);
        }
        for (const auto& pc : paramChanges) {
            std::string bare = startsWith(pc.second, "params.") ? pc.second.substr(7) : pc.second;
            auto uses = [&](const std::vector<std::string>& params) {
                for (const auto& prm : params) {
                    if (prm == pc.second || prm == bare) return true;
                }
                return false;
            };
            for (const auto& q : hw.all) {
                if (uses(q.rowParams)) {
                    // The clauses that use the parameter, as written.
                    std::vector<std::string> where;
                    for (const auto& cl : q.clauses) {
                        if (cl.second.find(bare) == std::string::npos) continue;
                        std::string up = cl.first;
                        for (auto& ch : up) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                        where.push_back(up + " " + cl.second);
                    }
                    addRec(q.target, "", 0, "", {pc.first}, d2d::join(where, " ; "), q.file);
                }
                for (const auto& col : q.columns) {
                    if (uses(col.params)) addRec(q.target, col.name, 0, "", {pc.first}, col.expr, q.file);
                }
            }
        }
        auto has = [](const std::vector<std::string>& v, const std::string& x) {
            return std::find(v.begin(), v.end(), x) != v.end();
        };
        auto headHasColumn = [&](const std::string& id, const std::string& col) {
            const dq::Table* t = hschema.find(id.substr(4));
            if (!t) return true;  // unknown: assume yes
            for (const auto& c : t->columns) {
                if (columnKey(c.name) == col) return true;
            }
            return false;
        };
        auto refHits = [&](const ColumnRef& ref, const std::string& table, const std::string& column) {
            if (!has(ref.tables, table)) return false;
            if (ref.column != column && ref.column != "*") return false;
            return ref.tables.size() == 1 || headHasColumn(table, column);
        };
        while (!queue.empty()) {
            Recalc r = a.recalc[queue.front()];
            queue.pop_front();
            if (opt.maxDepth > 0 && r.hop >= opt.maxDepth) continue;
            std::string via = a.label(r.table) + "." + (r.column.empty() ? "*" : r.column);
            for (const auto& q : hw.all) {
                if (q.target == r.table || (!has(q.sources, r.table) && !has(q.starFrom, r.table))) continue;
                if (r.column.empty()) {
                    addRec(q.target, "", r.hop + 1, via, r.causes, "", q.file);
                    continue;
                }
                for (const auto& col : q.columns) {
                    for (const auto& ref : col.refs) {
                        if (refHits(ref, r.table, r.column)) {
                            addRec(q.target, col.name, r.hop + 1, via, r.causes, col.expr, q.file);
                            break;
                        }
                    }
                }
                for (const auto& ref : q.rowRefs) {
                    if (refHits(ref, r.table, r.column)) {
                        addRec(q.target, "", r.hop + 1, via, r.causes, "", q.file);
                        break;
                    }
                }
                if (has(q.starFrom, r.table)) addRec(q.target, r.column, r.hop + 1, via, r.causes, r.column, q.file);
            }
        }
        std::stable_sort(a.recalc.begin(), a.recalc.end(), [&](const Recalc& x, const Recalc& y) {
            if (x.hop != y.hop) return x.hop < y.hop;
            if (x.table != y.table) return a.label(x.table) < a.label(y.table);
            return x.column < y.column;
        });
    }

    // 8. Verdict.
    a.verdict = maxLevel(a.changes);
    if (!a.broken.empty()) a.verdict = Level::Breaking;

    // 9. Owners.
    std::vector<OwnerRule> yamlRules, codeRules;
    if (!opt.ownersText.empty()) {
        if (toLower(baseName(opt.ownersPath)).find("codeowners") != std::string::npos) parseCodeowners(opt.ownersText, codeRules);
        else parseOwnersYaml(opt.ownersText, yamlRules, a.warnings, opt.ownersPath);
    }
    for (size_t i = 0; i < head.ownerFiles.size(); ++i) {
        std::string p = toLower(head.ownerPaths[i]);
        if (p.find("codeowners") != std::string::npos) parseCodeowners(head.ownerFiles[i], codeRules);
        else if (opt.ownersText.empty()) parseOwnersYaml(head.ownerFiles[i], yamlRules, a.warnings, head.ownerPaths[i]);
    }
    auto codeOwners = [&](const std::string& path) {
        std::vector<std::string> r;
        for (const auto& rule : codeRules) {
            if (pathPatternMatch(rule.pattern, path)) r = rule.owners;  // the last match wins
        }
        return r;
    };
    auto ownersOf = [&](const std::string& id) {
        std::vector<std::string> r;
        auto addAll = [&](const std::vector<std::string>& v) {
            for (const auto& o : v) {
                if (std::find(r.begin(), r.end(), o) == r.end()) r.push_back(o);
            }
        };
        const Entity* e = a.entity(id);
        std::string name = e ? e->label : a.label(id);
        for (const auto& rule : yamlRules) {
            bool hit = false;
            if (rule.kind == OwnerRule::Table && e && e->kind == "table")
                hit = globMatch(rule.pattern, toLower(name)) || globMatch(rule.pattern, id.substr(4));
            else if (rule.kind == OwnerRule::Dag && e && e->kind == "dag")
                hit = globMatch(rule.pattern, name) || globMatch(rule.pattern, id.substr(4));
            else if (rule.kind == OwnerRule::Path && e) {
                for (const auto& f : e->files) hit |= pathPatternMatch(rule.pattern, f);
            }
            if (hit) addAll(rule.owners);
        }
        if (e) {
            for (const auto& f : e->files) addAll(codeOwners(f));
        }
        return r;
    };
    std::map<std::string, size_t> reviewerIndex;
    auto addReviewer = [&](const std::string& owner, const std::string& reason) {
        auto it = reviewerIndex.find(owner);
        if (it == reviewerIndex.end()) {
            reviewerIndex[owner] = a.reviewers.size();
            a.reviewers.push_back({owner, {}});
            it = reviewerIndex.find(owner);
        }
        auto& rs = a.reviewers[it->second].reasons;
        if (std::find(rs.begin(), rs.end(), reason) == rs.end()) rs.push_back(reason);
    };
    for (const auto& im : a.impacted) {
        auto o = ownersOf(im.id);
        if (o.empty()) continue;
        a.ownersOf[im.id] = o;
        for (const auto& x : o) addReviewer(x, a.label(im.id));
    }
    for (const auto& p : a.changedFiles) {
        std::vector<std::string> o = codeOwners(p);
        for (const auto& rule : yamlRules) {
            if (rule.kind == OwnerRule::Path && pathPatternMatch(rule.pattern, p)) {
                for (const auto& x : rule.owners) {
                    if (std::find(o.begin(), o.end(), x) == o.end()) o.push_back(x);
                }
            }
        }
        if (o.empty()) continue;
        a.ownersOf["file:" + p] = o;
        for (const auto& x : o) addReviewer(x, p);
    }

    // Edges between impacted entities, for the diagram.
    std::set<std::string> hit;
    for (const auto& im : a.impacted) hit.insert(im.id);
    for (const auto& b : a.broken) {
        for (const auto& r : b.readers) hit.insert(r);
        hit.insert(b.table);
    }
    for (const auto& id : hit) {
        auto it = hg.out.find(id);
        if (it == hg.out.end()) continue;
        for (const auto& to : it->second) {
            if (hit.count(to)) a.impactEdges.emplace_back(id, to);
        }
    }
    a.headPages = std::move(headPages);
    say("changes: " + std::to_string(a.changes.size()) + ", impacted: " + std::to_string(a.impacted.size()) +
        ", broken links: " + std::to_string(a.broken.size()));
    return a;
}

}  // namespace imp
