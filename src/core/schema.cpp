// SPDX-License-Identifier: MIT
#include "schema.hpp"

#include <algorithm>
#include <cctype>

#include "textutil.hpp"
#include "util.hpp"

namespace imp {

using d2d::iequals;
using d2d::toLower;
using d2d::trim;

std::string columnKey(const std::string& name) {
    std::string r;
    for (char c : trim(name)) {
        if (c != '"' && c != '`' && c != '[' && c != ']') r += c;
    }
    return toLower(r);
}

const dq::Table* Schema::find(const std::string& key) const {
    auto it = tables.find(key);
    return it == tables.end() ? nullptr : &it->second;
}

bool Schema::hasDefault(const std::string& tableKey, const std::string& column) const {
    auto it = defaults.find(tableKey);
    return it != defaults.end() && it->second.count(columnKey(column)) != 0;
}

namespace {

// Tokens of one statement: words (with quotes and dots kept), strings, numbers,
// punctuation, and (...) groups as one token.
struct Tok {
    std::string text;
    bool group = false;  // "( ... )"
    bool str = false;    // '...'
};

std::vector<Tok> lex(const std::string& s) {
    std::vector<Tok> out;
    size_t i = 0, n = s.size();
    while (i < n) {
        char c = s[i];
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
            continue;
        }
        Tok t;
        if (c == '(') {
            int depth = 0;
            size_t j = i;
            char q = 0;
            for (; j < n; ++j) {
                char d = s[j];
                if (q) {
                    if (d == q) q = 0;
                    continue;
                }
                if (d == '\'' || d == '"' || d == '`') q = d;
                else if (d == '(') ++depth;
                else if (d == ')' && --depth == 0) break;
            }
            t.text = s.substr(i, j - i + 1);
            t.group = true;
            i = j + 1;
        } else if (c == '\'') {
            size_t j = i + 1;
            while (j < n) {
                if (s[j] == '\\') j += 2;
                else if (s[j] == '\'' && j + 1 < n && s[j + 1] == '\'') j += 2;
                else if (s[j] == '\'') break;
                else ++j;
            }
            t.text = s.substr(i, j - i + 1);
            t.str = true;
            i = j + 1;
        } else if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '"' || c == '`' || c == '[' ||
                   (c & 0x80)) {
            size_t j = i;
            while (j < n) {
                char d = s[j];
                if (d == '"' || d == '`' || d == '[') {
                    char close = d == '[' ? ']' : d;
                    size_t e = s.find(close, j + 1);
                    j = e == std::string::npos ? n : e + 1;
                } else if (std::isalnum(static_cast<unsigned char>(d)) || d == '_' || d == '.' || d == '$' ||
                           (d & 0x80)) {
                    ++j;
                } else {
                    break;
                }
            }
            t.text = s.substr(i, j - i);
            i = j;
        } else {
            t.text = std::string(1, c);
            ++i;
        }
        out.push_back(std::move(t));
    }
    return out;
}

struct Reader {
    std::vector<Tok> t;
    size_t p = 0;
    bool is(const char* w, size_t k = 0) const { return p + k < t.size() && !t[p + k].str && iequals(t[p + k].text, w); }
    bool eat(const char* w) {
        if (!is(w)) return false;
        ++p;
        return true;
    }
    bool eat2(const char* a, const char* b) {
        if (!is(a) || !is(b, 1)) return false;
        p += 2;
        return true;
    }
    std::string next() { return p < t.size() ? t[p++].text : std::string(); }
    bool done() const { return p >= t.size(); }
    void skipOnCluster() {
        if (is("on") && is("cluster", 1)) p += 3;
    }
    // Text up to a top level ',' (or the end), as written.
    std::string untilComma() {
        std::string r;
        while (!done() && !(t[p].text == "," && !t[p].str && !t[p].group)) {
            if (!r.empty()) r += ' ';
            r += t[p++].text;
        }
        if (!done()) ++p;
        return r;
    }
};

std::string unquoteString(const std::string& s) {
    if (s.size() >= 2 && s.front() == '\'' && s.back() == '\'') return d2d::replaceAll(s.substr(1, s.size() - 2), "''", "'");
    return s;
}

bool hasDefaultWord(const std::string& def) {
    std::string l = " " + toLower(def) + " ";
    return l.find(" default ") != std::string::npos || l.find(" materialized ") != std::string::npos ||
           l.find(" generated ") != std::string::npos || l.find(" serial ") != std::string::npos ||
           l.find(" bigserial ") != std::string::npos || l.find(" smallserial ") != std::string::npos;
}

// Parses one column definition "name Type ..." in the dialect of the table.
bool parseColumn(const std::string& def, const dq::Table& table, dq::Column& out) {
    std::string sql = "CREATE TABLE dag2impact_tmp (" + def + ")";
    if (table.dialect == dq::Dialect::ClickHouse) sql += " ENGINE = Memory";
    dq::DdlResult r = dq::parseDdl(sql, table.file, table.dialect);
    if (r.tables.empty() || r.tables[0].columns.empty()) return false;
    dq::Table& t = r.tables[0];
    t.dialect = table.dialect;
    dq::finalizeColumns(t);
    out = t.columns[0];
    return true;
}

struct Pos {
    size_t file = 0;
    size_t offset = 0;
    bool operator<(const Pos& o) const { return file != o.file ? file < o.file : offset < o.offset; }
    bool operator>(const Pos& o) const { return o < *this; }
};

// The text of one column definition in a line: from its name to the next comma outside parentheses.
std::string columnDefinition(const std::string& line, const std::string& name) {
    std::string low = d2d::toLower(line), n = d2d::toLower(name);
    auto ident = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_'; };
    size_t pos = 0;
    while ((pos = low.find(n, pos)) != std::string::npos) {
        size_t end = pos + n.size();
        if ((pos == 0 || !ident(low[pos - 1])) && (end >= low.size() || !ident(low[end]))) break;
        pos = end;
    }
    if (pos == std::string::npos) return line;
    int depth = 0;
    bool quote = false;
    size_t i = pos;
    for (; i < line.size(); ++i) {
        char ch = line[i];
        if (ch == '\'') quote = !quote;
        if (quote) continue;
        if (ch == '(') ++depth;
        if (ch == ')' && --depth < 0) break;
        if (ch == ',' && depth == 0) break;
    }
    return line.substr(pos, i - pos);
}

struct Stmt {
    Pos pos;
    const d2d::SourceFile* file = nullptr;
    SqlPiece piece;
};

std::string where(const Stmt& s) { return s.file->path + ":" + std::to_string(s.piece.line); }

class Builder {
public:
    Builder(const Snapshot& snap, dq::Dialect hint) : snap_(snap), hint_(hint) {}

    Schema run() {
        std::vector<dq::Table> all;
        for (size_t fi = 0; fi < snap_.files.size(); ++fi) {
            const auto& f = snap_.files[fi];
            if (!f.isSql) continue;
            dq::DdlResult r = dq::parseDdl(f.text, f.path, hint_);
            for (auto& w : r.warnings) out_.warnings.push_back(w);
            for (auto& t : r.tables) all.push_back(std::move(t));
            for (auto& p : splitSql(f.text)) {
                Stmt s;
                s.pos = {fi, p.offset};
                s.file = &f;
                s.piece = std::move(p);
                stmts_.push_back(std::move(s));
            }
        }
        dq::resolveTables(all, out_.warnings);
        for (auto& t : all) {
            if (t.alterOnly) continue;
            std::string key = t.key();
            collectDefaults(t);
            out_.tables.emplace(key, std::move(t));
        }
        findCreates();
        for (const auto& s : stmts_) apply(s);
        return std::move(out_);
    }

private:
    const Snapshot& snap_;
    dq::Dialect hint_;
    Schema out_;
    std::vector<Stmt> stmts_;
    std::map<std::string, std::vector<const Stmt*>> creates_;  // key -> CREATE TABLE statements in order
    std::map<std::string, Pos> definedAt_;                     // key -> position of the definition in use

    void collectDefaults(const dq::Table& t) {
        const d2d::SourceFile* f = snap_.find(t.file);
        if (!f) return;
        for (const auto& c : t.columns) {
            std::string def = columnDefinition(lineAt(f->text, c.line), c.name);
            if (hasDefaultWord(def)) out_.defaults[t.key()].insert(columnKey(c.name));
        }
    }

    static std::string nameAfterCreate(const SqlPiece& p) {
        Reader r{lex(p.clean)};
        r.eat("create");
        while (!r.done() && !r.is("table")) r.next();
        if (!r.eat("table")) return {};
        if (r.is("if")) r.p += 3;
        return dq::tableKey(r.next());
    }

    void findCreates() {
        for (const auto& s : stmts_) {
            if (s.piece.first != "CREATE TABLE") continue;
            std::string key = nameAfterCreate(s.piece);
            if (!key.empty()) creates_[key].push_back(&s);
        }
        for (auto& c : creates_) {
            if (!out_.tables.count(c.first)) continue;
            definedAt_[c.first] = c.second.front()->pos;
        }
    }

    bool after(const std::string& key, const Pos& p) const {
        auto it = definedAt_.find(key);
        return it == definedAt_.end() || p > it->second;
    }

    // A table dropped and created again later: the later definition is the one in use.
    void recreateAfter(const std::string& key, const Pos& dropPos) {
        auto it = creates_.find(key);
        if (it == creates_.end()) return;
        for (const Stmt* c : it->second) {
            if (!(c->pos > dropPos)) continue;
            dq::DdlResult r = dq::parseDdl(c->piece.raw, c->file->path, hint_);
            for (auto& t : r.tables) {
                if (t.alterOnly || t.key() != key || t.columns.empty()) continue;
                // Keep the line numbers of the file.
                int shift = c->piece.line - 1;
                t.line += shift;
                for (auto& col : t.columns) col.line += shift;
                dq::finalizeColumns(t);
                out_.tables[key] = t;
                collectDefaults(out_.tables[key]);
                definedAt_[key] = c->pos;
                return;
            }
        }
    }

    void apply(const Stmt& s) {
        const std::string& f = s.piece.first;
        if (f == "ALTER TABLE") alter(s);
        else if (f == "DROP TABLE") drop(s);
        else if (f == "RENAME TABLE") renameTables(s);
        else if (f == "COMMENT ON") commentOn(s);
    }

    void drop(const Stmt& s) {
        Reader r{lex(s.piece.clean)};
        r.p = 2;
        if (r.eat("if")) r.eat("exists");
        while (!r.done()) {
            std::string name = r.next();
            if (name == ",") continue;
            if (iequals(name, "on") || iequals(name, "cascade") || iequals(name, "restrict") || iequals(name, "sync"))
                break;
            std::string key = dq::tableKey(name);
            bool recreated = false;
            if (auto it = creates_.find(key); it != creates_.end()) {
                for (const Stmt* c : it->second) recreated |= c->pos > s.pos;
            }
            if (recreated) {
                // DROP + CREATE in the same script: the table stays, maybe with a new definition.
                if (out_.tables.count(key) && definedAt_.count(key) && definedAt_[key] < s.pos) recreateAfter(key, s.pos);
                continue;
            }
            if (out_.tables.erase(key)) out_.dropped[key] = where(s);
        }
    }

    void renameOne(const std::string& from, const std::string& to, const Stmt& s) {
        std::string a = dq::tableKey(from), b = dq::tableKey(to);
        auto it = out_.tables.find(a);
        if (it == out_.tables.end() || !after(a, s.pos)) return;
        dq::Table t = std::move(it->second);
        out_.tables.erase(it);
        std::string full = to;
        size_t dot = full.rfind('.');
        t.schema = dot == std::string::npos ? std::string() : columnKey(full.substr(0, dot));
        t.name = columnKey(dot == std::string::npos ? full : full.substr(dot + 1));
        out_.tables[b] = std::move(t);
        if (out_.defaults.count(a)) out_.defaults[b] = out_.defaults[a];
        out_.renamed[a] = b;
        definedAt_[b] = s.pos;
    }

    void renameTables(const Stmt& s) {
        Reader r{lex(s.piece.clean)};
        r.p = 2;
        while (!r.done()) {
            std::string from = r.next();
            if (!r.eat("to")) break;
            std::string to = r.next();
            renameOne(from, to, s);
            r.skipOnCluster();
            if (!r.eat(",")) break;
        }
    }

    void commentOn(const Stmt& s) {
        Reader r{lex(s.piece.clean)};
        r.p = 2;
        bool column = r.eat("column");
        if (!column && !r.eat("table")) return;
        std::string name = r.next();
        if (!r.eat("is")) return;
        std::string text = unquoteString(r.next());
        if (column) {
            size_t dot = name.rfind('.');
            if (dot == std::string::npos) return;
            std::string key = dq::tableKey(name.substr(0, dot));
            auto it = out_.tables.find(key);
            if (it == out_.tables.end()) return;
            for (auto& c : it->second.columns) {
                if (columnKey(c.name) == columnKey(name.substr(dot + 1))) c.comment = text;
            }
        } else {
            auto it = out_.tables.find(dq::tableKey(name));
            if (it != out_.tables.end()) it->second.comment = text;
        }
    }

    dq::Column* findColumn(dq::Table& t, const std::string& name) {
        for (auto& c : t.columns) {
            if (columnKey(c.name) == columnKey(name)) return &c;
        }
        return nullptr;
    }

    static std::vector<std::string> groupItems(const std::string& group) {
        // "(a, b)" -> {"a", "b"}; "a" -> {"a"}
        std::string g = trim(group);
        if (g.size() >= 2 && g.front() == '(' && g.back() == ')') g = g.substr(1, g.size() - 2);
        std::vector<std::string> items;
        std::string cur;
        int depth = 0;
        for (char c : g) {
            if (c == '(') ++depth;
            if (c == ')') --depth;
            if (c == ',' && depth == 0) {
                items.push_back(trim(cur));
                cur.clear();
            } else {
                cur += c;
            }
        }
        if (!trim(cur).empty()) items.push_back(trim(cur));
        return items;
    }

    void alter(const Stmt& s) {
        Reader r{lex(s.piece.clean)};
        r.p = 2;
        if (r.eat("if")) r.eat("exists");
        r.eat("only");
        std::string name = r.next();
        std::string key = dq::tableKey(name);
        r.skipOnCluster();
        auto it = out_.tables.find(key);
        if (it == out_.tables.end() || !after(key, s.pos)) return;
        dq::Table& t = it->second;
        while (!r.done()) {
            Reader a{lex(r.untilComma())};
            alterAction(a, t, key, s);
            if (!out_.tables.count(key)) break;  // renamed: `t` is gone
        }
    }

    void alterAction(Reader& a, dq::Table& t, const std::string& key, const Stmt& s) {
        if (a.eat("add")) {
            if (a.is("constraint") || a.is("primary") || a.is("unique") || a.is("check") || a.is("index") ||
                a.is("projection") || a.is("foreign") || a.is("exclude") || a.is("statistic") || a.is("statistics"))
                return;
            a.eat("column");
            if (a.is("if")) a.p += 3;
            std::string def;
            while (!a.done()) {
                if (a.is("after") || a.is("first")) break;
                if (!def.empty()) def += ' ';
                def += a.next();
            }
            dq::Column c;
            if (!parseColumn(def, t, c)) return;
            if (findColumn(t, c.name)) return;  // ADD COLUMN IF NOT EXISTS of a column that is there
            c.line = s.piece.line;
            t.columns.push_back(c);
            out_.columnWhere[key][columnKey(c.name)] = where(s);
            if (hasDefaultWord(def)) out_.defaults[key].insert(columnKey(c.name));
            else out_.defaults[key].erase(columnKey(c.name));
        } else if (a.eat("drop")) {
            if (a.is("constraint") || a.is("index") || a.is("projection") || a.is("partition") || a.is("default") ||
                a.is("statistic") || a.is("statistics"))
                return;
            a.eat("column");
            if (a.is("if")) a.p += 2;
            std::string col = a.next();
            auto& cols = t.columns;
            cols.erase(std::remove_if(cols.begin(), cols.end(),
                                      [&](const dq::Column& c) { return columnKey(c.name) == columnKey(col); }),
                       cols.end());
            out_.columnWhere[key][columnKey(col)] = where(s);
        } else if (a.eat("modify")) {
            if (a.eat("column")) {
                if (a.is("if")) a.p += 2;
                std::string col = a.next();
                dq::Column* c = findColumn(t, col);
                if (!c) return;
                if (a.eat("comment")) {
                    c->comment = unquoteString(a.next());
                    return;
                }
                if (a.done() || a.is("ttl") || a.is("codec") || a.is("remove") || a.is("modify") || a.is("settings"))
                    return;
                std::string def = col;
                while (!a.done()) def += " " + a.next();
                dq::Column nc;
                if (!parseColumn(def, t, nc)) return;
                nc.line = s.piece.line;
                if (nc.comment.empty()) nc.comment = c->comment;
                nc.name = c->name;
                *c = nc;
            } else if (a.eat2("order", "by")) {
                std::string rest;
                while (!a.done()) rest += (rest.empty() ? "" : " ") + a.next();
                t.orderBy = groupItems(rest);
            } else if (a.eat("comment")) {
                t.comment = unquoteString(a.next());
            }
        } else if (a.eat("alter")) {
            a.eat("column");
            std::string col = a.next();
            dq::Column* c = findColumn(t, col);
            if (!c) return;
            if (a.eat("type") || (a.eat("set") && a.eat("data") && a.eat("type"))) {
                std::string type;
                while (!a.done() && !a.is("using") && !a.is("collate")) type += (type.empty() ? "" : " ") + a.next();
                dq::Column nc;
                if (!parseColumn(col + " " + type, t, nc)) return;
                c->type = nc.type;
                c->baseType = nc.baseType;
                c->cls = nc.cls;
                c->enumValues = nc.enumValues;
                c->line = s.piece.line;
            } else if (a.is("set") || a.is("drop")) {
                bool set = a.eat("set");
                if (!set) a.eat("drop");
                if (a.eat2("not", "null")) {
                    c->declaredNotNull = set;
                    c->nullable = !set;
                    c->line = s.piece.line;
                } else if (a.eat("default")) {
                    if (set) out_.defaults[key].insert(columnKey(c->name));
                    else out_.defaults[key].erase(columnKey(c->name));
                }
            }
        } else if (a.eat("rename")) {
            if (a.eat("column")) {
                std::string from = a.next();
                if (!a.eat("to")) return;
                std::string to = a.next();
                dq::Column* c = findColumn(t, from);
                if (!c) return;
                c->name = columnKey(to);
                out_.renamedColumns[key][columnKey(from)] = columnKey(to);
            } else if (a.eat("to")) {
                std::string to = a.next();
                // PostgreSQL: RENAME TO keeps the schema.
                if (to.find('.') == std::string::npos && !t.schema.empty()) to = t.schema + "." + to;
                renameOne(key, to, s);
            }
        } else if (a.eat("comment")) {
            if (a.eat("column")) {
                if (a.is("if")) a.p += 2;
                std::string col = a.next();
                if (dq::Column* c = findColumn(t, col)) c->comment = unquoteString(a.next());
            }
        } else if (a.eat("set")) {
            if (a.eat2("distributed", "by")) {
                std::string rest;
                while (!a.done()) rest += (rest.empty() ? "" : " ") + a.next();
                t.distributedBy = groupItems(rest);
            } else if (a.eat("distributed") && a.eat("randomly")) {
                t.distributedBy.clear();
            }
        }
    }
};

}  // namespace

Schema buildSchema(const Snapshot& s, dq::Dialect hint) { return Builder(s, hint).run(); }

}  // namespace imp
