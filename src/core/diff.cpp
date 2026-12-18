// SPDX-License-Identifier: MIT
#include "diff.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "util.hpp"

namespace imp {

using d2d::join;
using d2d::startsWith;
using d2d::toLower;
using d2d::trim;

const char* levelName(Level l) {
    switch (l) {
        case Level::Breaking: return "breaking";
        case Level::Warning: return "warning";
        default: return "safe";
    }
}

bool parseLevel(const std::string& text, Level& l) {
    std::string t = toLower(trim(text));
    if (t == "breaking" || t == "red" || t == "error") l = Level::Breaking;
    else if (t == "warning" || t == "yellow" || t == "warn") l = Level::Warning;
    else if (t == "safe" || t == "green") l = Level::Safe;
    else return false;
    return true;
}

Level maxLevel(const std::vector<Change>& changes) {
    Level m = Level::Safe;
    for (const auto& c : changes) m = std::max(m, c.level);
    return m;
}

std::string normType(const std::string& type) {
    std::string r;
    for (char c : type) {
        if (!std::isspace(static_cast<unsigned char>(c))) r += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return r;
}

namespace {

// "nullable(lowcardinality(string))" -> inner "string", flags.
struct TypeInfo {
    std::string inner;  // normalized, without Nullable / LowCardinality
    std::string name;   // inner without arguments: "decimal", "varchar", "datetime64"
    std::vector<std::string> args;
    bool lowCardinality = false;
};

std::string unwrap(std::string t, const char* wrapper, bool& found) {
    std::string w = std::string(wrapper) + "(";
    if (startsWith(t, w) && t.back() == ')') {
        found = true;
        return t.substr(w.size(), t.size() - w.size() - 1);
    }
    return t;
}

TypeInfo typeInfo(const std::string& type, dq::Dialect dialect) {
    TypeInfo ti;
    std::string t = normType(type);
    bool nul = false;
    for (int i = 0; i < 3; ++i) {
        t = unwrap(t, "nullable", nul);
        t = unwrap(t, "lowcardinality", ti.lowCardinality);
    }
    // PostgreSQL spellings
    static const std::pair<const char*, const char*> aliases[] = {
        {"charactervarying", "varchar"}, {"character", "char"},     {"doubleprecision", "float8"},
        {"timestampwithouttimezone", "timestamp"}, {"timestampwithtimezone", "timestamptz"},
        {"timewithouttimezone", "time"}, {"integer", "int4"},     {"int", "int4"},
        {"smallint", "int2"},          {"bigint", "int8pg"},       {"serial", "int4"},
        {"bigserial", "int8pg"},       {"smallserial", "int2"},    {"real", "float4"},
        {"boolean", "bool"},           {"decimal", "numeric"},     {"bpchar", "char"}};
    size_t paren = t.find('(');
    std::string name = paren == std::string::npos ? t : t.substr(0, paren);
    std::string rest = paren == std::string::npos ? std::string() : t.substr(paren);
    for (const auto& a : aliases) {
        if (name == a.first) {
            name = a.second;
            break;
        }
    }
    // PostgreSQL int8 is bigint; ClickHouse Int8 is one byte.
    if (dq::isPostgresLike(dialect)) {
        if (name == "int8") name = "int8pg";
        else if (name == "float") name = "float8";
    }
    ti.name = name;
    ti.inner = name + rest;
    if (!rest.empty() && rest.back() == ')') {
        std::string in = rest.substr(1, rest.size() - 2);
        int depth = 0;
        std::string cur;
        for (char c : in) {
            if (c == '(') ++depth;
            if (c == ')') --depth;
            if (c == ',' && depth == 0) {
                ti.args.push_back(cur);
                cur.clear();
            } else {
                cur += c;
            }
        }
        ti.args.push_back(cur);
    }
    return ti;
}

int argNum(const TypeInfo& t, size_t i, int def) {
    if (i >= t.args.size()) return def;
    const std::string& a = t.args[i];
    if (a.empty() || !std::isdigit(static_cast<unsigned char>(a[0]))) return def;
    return std::atoi(a.c_str());
}

struct IntInfo {
    int bits = 0;
    bool isSigned = true;
};

bool intInfo(const TypeInfo& t, IntInfo& out) {
    const std::string& n = t.name;
    static const std::pair<const char*, IntInfo> pg[] = {{"int2", {16, true}}, {"int4", {32, true}}, {"int8pg", {64, true}}};
    for (const auto& p : pg) {
        if (n == p.first) {
            out = p.second;
            return true;
        }
    }
    bool u = startsWith(n, "uint");
    std::string digits = n.substr(u ? 4 : (startsWith(n, "int") ? 3 : n.size()));
    if (digits.empty() || !std::all_of(digits.begin(), digits.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
        return false;
    out.bits = std::atoi(digits.c_str());
    out.isSigned = !u;
    // ClickHouse Int8 is 8 bits; PostgreSQL int8 is mapped to "int8pg" above (the parser gives the base type).
    return out.bits > 0;
}

bool isFloat(const TypeInfo& t, int& bits) {
    if (t.name == "float32" || t.name == "float4") bits = 32;
    else if (t.name == "float64" || t.name == "float8" || t.name == "float" || t.name == "double") bits = 64;
    else return false;
    return true;
}

// Decimal: precision, scale. ClickHouse Decimal32(S) = (9, S) ...
bool decimalInfo(const TypeInfo& t, int& p, int& s) {
    if (t.name == "numeric") {
        p = argNum(t, 0, 1000);
        s = argNum(t, 1, t.args.empty() ? 500 : 0);
        return true;
    }
    if (t.name == "decimal") {
        p = argNum(t, 0, 10);
        s = argNum(t, 1, 0);
        return true;
    }
    if (t.name == "decimal32" || t.name == "decimal64" || t.name == "decimal128" || t.name == "decimal256") {
        p = t.name == "decimal32" ? 9 : t.name == "decimal64" ? 18 : t.name == "decimal128" ? 38 : 76;
        s = argNum(t, 0, 0);
        return true;
    }
    return false;
}

// Strings: max length, 0 = unlimited; fixed = exact length.
bool stringInfo(const TypeInfo& t, int& len, bool& fixed) {
    fixed = false;
    if (t.name == "string" || t.name == "text" || t.name == "citext") {
        len = 0;
        return true;
    }
    if (t.name == "varchar") {
        len = argNum(t, 0, 0);
        return true;
    }
    if (t.name == "fixedstring" || t.name == "char") {
        len = argNum(t, 0, 1);
        fixed = true;
        return true;
    }
    return false;
}

// Dates: rank 1 date, 2 date32, 3 datetime (seconds), 4 datetime64 / timestamp with precision.
bool dateInfo(const TypeInfo& t, int& rank, int& precision) {
    precision = 0;
    if (t.name == "date") rank = 1;
    else if (t.name == "date32") rank = 2;
    else if (t.name == "datetime") rank = 3;
    else if (t.name == "datetime64") {
        rank = 4;
        precision = argNum(t, 0, 3);
    } else if (t.name == "timestamp" || t.name == "timestamptz") {
        rank = 4;
        precision = argNum(t, 0, 6);
    } else {
        return false;
    }
    return true;
}

bool isEnum(const TypeInfo& t) { return t.name == "enum8" || t.name == "enum16" || t.name == "enum"; }

std::string exprList(const std::vector<std::string>& v) { return v.empty() ? std::string("-") : join(v, ", "); }

std::string norm(const std::vector<std::string>& v) {
    std::vector<std::string> r;
    for (const auto& x : v) r.push_back(normType(x));
    return join(r, ",");
}

std::string loc(const dq::Table& t, int line) { return t.file + ":" + std::to_string(line > 0 ? line : t.line); }

std::string displayName(const dq::Table& t) { return t.fullName(); }

}  // namespace

Level typeChangeLevel(const dq::Column& before, const dq::Column& after, dq::Dialect dialect, std::string& note) {
    TypeInfo a = typeInfo(before.type, dialect), b = typeInfo(after.type, dialect);
    if (a.inner == b.inner) {
        if (a.lowCardinality != b.lowCardinality) note = "storage only (LowCardinality)";
        return Level::Safe;
    }
    IntInfo ia, ib;
    int fa = 0, fb = 0, pa = 0, sa = 0, pb = 0, sb = 0, la = 0, lb = 0, ra = 0, rb = 0, qa = 0, qb = 0;
    bool xa = false, xb = false;
    if (intInfo(a, ia) && intInfo(b, ib)) {
        if (ia.isSigned == ib.isSigned) {
            if (ib.bits > ia.bits) return note = "wider integer", Level::Warning;
            return note = "narrower integer: values may not fit", Level::Breaking;
        }
        if (!ia.isSigned && ib.isSigned && ib.bits > ia.bits) return note = "wider integer", Level::Warning;
        return note = ib.isSigned ? "signed integer of the same size: large values do not fit"
                                  : "unsigned integer: negative values do not fit",
               Level::Breaking;
    }
    if (intInfo(a, ia) && (isFloat(b, fb) || decimalInfo(b, pb, sb))) {
        return note = "integer to a fractional type: arithmetic and comparisons may change", Level::Warning;
    }
    if (isFloat(a, fa) && isFloat(b, fb)) {
        if (fb > fa) return note = "wider float", Level::Warning;
        return note = "narrower float: precision is lost", Level::Breaking;
    }
    if (decimalInfo(a, pa, sa) && decimalInfo(b, pb, sb)) {
        if (sb >= sa && pb - sb >= pa - sa) return note = "wider decimal", Level::Warning;
        return note = "smaller precision or scale: values may not fit or are rounded", Level::Breaking;
    }
    if (decimalInfo(a, pa, sa) && isFloat(b, fb)) return note = "decimal to float: exact values become approximate", Level::Breaking;
    if (stringInfo(a, la, xa) && stringInfo(b, lb, xb)) {
        if (xa || xb) {
            if (xa && !xb && (lb == 0 || lb >= la)) return note = "fixed length to variable length", Level::Warning;
            return note = "fixed length string changed", Level::Breaking;
        }
        if (lb == 0 || (la != 0 && lb > la)) return note = "longer string", Level::Warning;
        return note = "shorter string: long values do not fit", Level::Breaking;
    }
    if (dateInfo(a, ra, qa) && dateInfo(b, rb, qb)) {
        if (rb > ra || (rb == ra && qb > qa)) {
            if (ra <= 2 && rb >= 3) return note = "date to date and time", Level::Warning;
            return note = "wider range or precision", Level::Warning;
        }
        if (ra >= 3 && rb <= 2) return note = "the time part is lost", Level::Breaking;
        return note = "smaller range or precision", Level::Breaking;
    }
    if (isEnum(a) && isEnum(b)) {
        // Values are compared by the caller; here only the storage size.
        return note = "Enum storage changed", Level::Safe;
    }
    if (isEnum(a) && stringInfo(b, lb, xb) && !xb) return note = "Enum to string: any value is now allowed", Level::Warning;
    if (stringInfo(a, la, xa) && isEnum(b)) return note = "string to Enum: other values are rejected", Level::Breaking;
    return note = "incompatible type", Level::Breaking;
}

SchemaDiff diffSchemas(const Schema& base, const Schema& head) {
    SchemaDiff d;
    auto add = [&](Change c) { d.changes.push_back(std::move(c)); };
    // The ALTER TABLE that changed a column, else the line of the column in CREATE TABLE.
    auto colLoc = [&](const dq::Table& t, const std::string& column, int line) {
        auto it = head.columnWhere.find(t.key());
        if (it != head.columnWhere.end()) {
            auto c = it->second.find(columnKey(column));
            if (c != it->second.end()) return c->second;
        }
        return loc(t, line);
    };

    for (const auto& kv : base.tables) {
        const std::string& key = kv.first;
        const dq::Table& bt = kv.second;
        const dq::Table* ht = head.find(key);
        if (!ht) {
            Change c;
            c.object = tableId(key);
            c.table = displayName(bt);
            auto rn = head.renamed.find(key);
            if (rn != head.renamed.end() && head.find(rn->second)) {
                c.level = Level::Breaking;
                c.kind = ChangeKind::TableRenamed;
                c.before = displayName(bt);
                c.after = displayName(*head.find(rn->second));
                c.file = loc(*head.find(rn->second), 0);
            } else {
                c.level = Level::Breaking;
                c.kind = ChangeKind::TableDropped;
                auto dr = head.dropped.find(key);
                c.file = dr != head.dropped.end() ? dr->second : loc(bt, 0);
            }
            add(c);
            continue;
        }
        const std::string tname = displayName(*ht);
        const std::string id = tableId(key);
        const dq::Dialect dialect = ht->dialect;

        // Columns: dropped, renamed, changed.
        std::vector<const dq::Column*> addedCols;
        for (const auto& hc : ht->columns) {
            bool found = false;
            for (const auto& bc : bt.columns) found |= columnKey(bc.name) == columnKey(hc.name);
            if (!found) addedCols.push_back(&hc);
        }
        auto renamedCols = head.renamedColumns.count(key) ? head.renamedColumns.at(key) : std::map<std::string, std::string>();
        std::set<std::string> renamedTargets;
        for (const auto& bc : bt.columns) {
            const dq::Column* hc = nullptr;
            for (const auto& c : ht->columns) {
                if (columnKey(c.name) == columnKey(bc.name)) hc = &c;
            }
            if (bc.computed) continue;
            if (!hc) {
                Change c;
                c.object = id;
                c.table = tname;
                c.column = bc.name;
                c.level = Level::Breaking;
                c.before = bc.type;
                auto rn = renamedCols.find(columnKey(bc.name));
                if (rn != renamedCols.end()) {
                    c.kind = ChangeKind::ColumnRenamed;
                    c.after = rn->second;
                    renamedTargets.insert(rn->second);
                } else {
                    c.kind = ChangeKind::ColumnDropped;
                    // A new column with the same type at the same place: probably a rename.
                    for (const dq::Column* ac : addedCols) {
                        if (normType(ac->type) == normType(bc.type) && !renamedTargets.count(columnKey(ac->name))) {
                            size_t bi = static_cast<size_t>(&bc - &bt.columns[0]);
                            size_t ai = static_cast<size_t>(ac - &ht->columns[0]);
                            if (bi == ai) {
                                c.note = "probably renamed to " + ac->name;
                                break;
                            }
                        }
                    }
                }
                c.file = colLoc(*ht, bc.name, 0);
                add(c);
                continue;
            }
            // Type
            TypeInfo ta = typeInfo(bc.type, dialect), tb = typeInfo(hc->type, dialect);
            if (normType(bc.type) != normType(hc->type)) {
                std::string note;
                Level lvl = typeChangeLevel(bc, *hc, dialect, note);
                bool onlyNull = ta.inner == tb.inner && ta.lowCardinality == tb.lowCardinality;
                bool onlyEnumValues = isEnum(ta) && isEnum(tb) && ta.name == tb.name;
                if (!onlyNull && !onlyEnumValues) {
                    Change c;
                    c.object = id;
                    c.table = tname;
                    c.column = hc->name;
                    c.kind = ChangeKind::TypeChanged;
                    c.level = lvl;
                    c.before = bc.type;
                    c.after = hc->type;
                    c.note = note;
                    c.file = colLoc(*ht, hc->name, hc->line);
                    add(c);
                }
            }
            // Enum values
            if (!bc.enumValues.empty() || !hc->enumValues.empty()) {
                std::vector<std::string> removed, added;
                for (const auto& v : bc.enumValues) {
                    if (std::find(hc->enumValues.begin(), hc->enumValues.end(), v) == hc->enumValues.end()) removed.push_back(v);
                }
                for (const auto& v : hc->enumValues) {
                    if (std::find(bc.enumValues.begin(), bc.enumValues.end(), v) == bc.enumValues.end()) added.push_back(v);
                }
                if (!bc.enumValues.empty() && !hc->enumValues.empty()) {
                    if (!removed.empty()) {
                        Change c;
                        c.object = id;
                        c.table = tname;
                        c.column = hc->name;
                        c.kind = ChangeKind::EnumValuesRemoved;
                        c.level = Level::Breaking;
                        c.before = join(removed, ", ");
                        c.file = colLoc(*ht, hc->name, hc->line);
                        add(c);
                    }
                    if (!added.empty()) {
                        Change c;
                        c.object = id;
                        c.table = tname;
                        c.column = hc->name;
                        c.kind = ChangeKind::EnumValuesAdded;
                        c.level = Level::Safe;
                        c.after = join(added, ", ");
                        c.file = colLoc(*ht, hc->name, hc->line);
                        add(c);
                    }
                } else if (bc.enumValues.empty() && !hc->enumValues.empty() && normType(bc.type) == normType(hc->type)) {
                    // A CHECK (x IN (...)) was added to a column of the same type.
                    Change c;
                    c.object = id;
                    c.table = tname;
                    c.column = hc->name;
                    c.kind = ChangeKind::CheckChanged;
                    c.level = Level::Breaking;
                    c.after = "IN (" + join(hc->enumValues, ", ") + ")";
                    c.note = "other values are rejected now";
                    c.file = colLoc(*ht, hc->name, hc->line);
                    add(c);
                }
            }
            // NULL
            if (bc.nullable != hc->nullable) {
                Change c;
                c.object = id;
                c.table = tname;
                c.column = hc->name;
                c.file = colLoc(*ht, hc->name, hc->line);
                if (!hc->nullable) {
                    c.kind = ChangeKind::NullableRemoved;
                    c.level = Level::Breaking;
                    c.note = dialect == dq::Dialect::ClickHouse ? "Nullable removed: NULL becomes the default value"
                                                                : "NOT NULL added: rows with NULL are rejected";
                } else {
                    c.kind = ChangeKind::NullableAdded;
                    c.level = Level::Warning;
                    c.note = "NULL values may appear: check readers that do not expect them";
                }
                c.before = bc.nullable ? "NULL" : "NOT NULL";
                c.after = hc->nullable ? "NULL" : "NOT NULL";
                add(c);
            }
            if (bc.comment != hc->comment) {
                Change c;
                c.object = id;
                c.table = tname;
                c.column = hc->name;
                c.kind = ChangeKind::CommentChanged;
                c.level = Level::Safe;
                c.before = bc.comment;
                c.after = hc->comment;
                c.file = colLoc(*ht, hc->name, hc->line);
                add(c);
            }
        }
        for (const dq::Column* ac : addedCols) {
            if (renamedTargets.count(columnKey(ac->name))) continue;
            Change c;
            c.object = id;
            c.table = tname;
            c.column = ac->name;
            c.kind = ChangeKind::ColumnAdded;
            c.after = ac->type;
            c.file = colLoc(*ht, ac->name, ac->line);
            bool def = head.hasDefault(key, ac->name);
            if (ac->computed || ac->nullable || def || dialect == dq::Dialect::ClickHouse) {
                c.level = Level::Safe;
                if (dialect == dq::Dialect::ClickHouse && !ac->nullable && !def)
                    c.note = "existing rows get the default value of the type";
            } else {
                c.level = Level::Warning;
                c.note = "NOT NULL without DEFAULT: writers that do not fill it fail";
            }
            add(c);
        }

        // Keys and layout
        auto keyChange = [&](ChangeKind kind, const std::vector<std::string>& a, const std::vector<std::string>& b,
                             Level lvl, const char* note) {
            if (norm(a) == norm(b)) return;
            Change c;
            c.object = id;
            c.table = tname;
            c.kind = kind;
            c.level = lvl;
            c.before = exprList(a);
            c.after = exprList(b);
            c.note = note;
            c.file = loc(*ht, 0);
            add(c);
        };
        keyChange(ChangeKind::OrderByChanged, bt.orderBy, ht->orderBy, Level::Breaking,
                  dialect == dq::Dialect::ClickHouse && ht->mergesBySortingKey()
                      ? "rows are merged by the new key: duplicates change"
                      : "sorting key changed: the table is rebuilt, queries may slow down");
        keyChange(ChangeKind::PartitionByChanged, bt.partitionBy, ht->partitionBy, Level::Breaking,
                  "partitions change: jobs that drop or replace partitions break");
        keyChange(ChangeKind::PrimaryKeyChanged, bt.primaryKey, ht->primaryKey, Level::Breaking,
                  "uniqueness and joins by the key change");
        keyChange(ChangeKind::DistributedByChanged, bt.distributedBy, ht->distributedBy, Level::Breaking,
                  "data is redistributed between segments");
        {
            std::vector<std::string> ua, ub;
            for (const auto& u : bt.uniqueKeys) ua.push_back("(" + join(u, ", ") + ")");
            for (const auto& u : ht->uniqueKeys) ub.push_back("(" + join(u, ", ") + ")");
            std::sort(ua.begin(), ua.end());
            std::sort(ub.begin(), ub.end());
            keyChange(ChangeKind::UniqueKeyChanged, ua, ub, Level::Warning, "unique constraints changed");
        }
        {
            std::vector<std::string> ca = bt.checks, cb = ht->checks;
            std::sort(ca.begin(), ca.end());
            std::sort(cb.begin(), cb.end());
            if (norm(ca) != norm(cb)) {
                bool added = false;
                for (const auto& x : cb) {
                    bool there = false;
                    for (const auto& y : ca) there |= normType(x) == normType(y);
                    added |= !there;
                }
                keyChange(ChangeKind::CheckChanged, ca, cb, added ? Level::Warning : Level::Safe,
                          added ? "a new CHECK may reject rows that writers send" : "a CHECK was removed");
            }
        }
        std::string ea = bt.engine, eb = ht->engine;
        if (toLower(ea) != toLower(eb)) {
            Change c;
            c.object = id;
            c.table = tname;
            c.kind = ChangeKind::EngineChanged;
            c.before = ea.empty() ? "-" : ea;
            c.after = eb.empty() ? "-" : eb;
            c.level = Level::Warning;
            if (bt.engineFamily() == ht->engineFamily()) c.note = "same engine family (replication changed)";
            else if (bt.mergesBySortingKey() != ht->mergesBySortingKey())
                c.note = ht->mergesBySortingKey() ? "rows with the same key will be merged" : "rows are no longer merged: duplicates stay";
            c.file = loc(*ht, 0);
            add(c);
        }
        if (bt.comment != ht->comment) {
            Change c;
            c.object = id;
            c.table = tname;
            c.kind = ChangeKind::CommentChanged;
            c.level = Level::Safe;
            c.before = bt.comment;
            c.after = ht->comment;
            c.file = loc(*ht, 0);
            add(c);
        }
    }
    for (const auto& kv : head.tables) {
        if (base.find(kv.first)) continue;
        bool renameTarget = false;
        for (const auto& r : head.renamed) renameTarget |= r.second == kv.first && base.find(r.first);
        if (renameTarget) continue;
        Change c;
        c.object = tableId(kv.first);
        c.table = displayName(kv.second);
        c.kind = ChangeKind::TableAdded;
        c.level = Level::Safe;
        c.file = loc(kv.second, 0);
        add(c);
    }
    return d;
}

}  // namespace imp
