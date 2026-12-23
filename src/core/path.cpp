// SPDX-License-Identifier: MIT
#include "path.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <set>
#include <sstream>
#include <tuple>

#include "report.hpp"
#include "util.hpp"

namespace imp {

using d2d::join;
using d2d::split;
using d2d::startsWith;
using d2d::trim;

namespace {

bool ru(const std::string& lang) { return lang == "ru"; }
std::string T(const std::string& lang, const char* en, const char* r) { return ru(lang) ? r : en; }

int toneOf(Level l) { return l == Level::Breaking ? 3 : l == Level::Warning ? 2 : 1; }

// Removes the Markdown code marks of the report texts.
std::string plain(const std::string& s) {
    std::string r;
    r.reserve(s.size());
    for (char c : s) {
        if (c != '`') r += c;
    }
    return r;
}

std::string stripLine(const std::string& file) {
    size_t c = file.rfind(':');
    if (c == std::string::npos || c + 1 >= file.size()) return file;
    for (size_t i = c + 1; i < file.size(); ++i) {
        if (file[i] < '0' || file[i] > '9') return file;
    }
    return file.substr(0, c);
}

std::string plural(const std::string& lang, size_t n, const char* en1, const char* enN, const char* ru1,
                   const char* ru2, const char* ru5) {
    std::string num = std::to_string(n);
    if (!ru(lang)) return num + " " + (n == 1 ? en1 : enN);
    size_t m10 = n % 10, m100 = n % 100;
    const char* w = (m10 == 1 && m100 != 11)                               ? ru1
                    : (m10 >= 2 && m10 <= 4 && (m100 < 12 || m100 > 14)) ? ru2
                                                                           : ru5;
    return num + " " + w;
}

std::string brokenShort(const BrokenLink& b, const Analysis& a, const std::string& lang) {
    std::string t = a.label(b.table);
    if (b.reason == "dropped") return T(lang, "reads dropped ", "читает удалённую ") + t;
    if (b.reason == "renamed") return T(lang, "reads old name ", "читает старое имя ") + t + " → " + b.detail;
    if (b.reason == "not_written") return T(lang, "reads ", "читает ") + t + T(lang, ", no longer written", ", её больше не пишут");
    if (b.reason == "value")
        return T(lang, "uses removed value '", "использует удалённое значение '") + b.detail + "' " + t + "." + b.column;
    if (!b.detail.empty()) return T(lang, "uses old column name ", "использует старое имя колонки ") + t + "." + b.column;
    return T(lang, "uses dropped column ", "использует удалённую колонку ") + t + "." + b.column;
}

// The entities a change belongs to: the object, or for a SQL file the tables it writes.
std::vector<std::string> changeTargets(const Change& c) {
    if (!startsWith(c.object, "file:")) return {c.object};
    std::vector<std::string> r;
    for (const auto& t : split(c.table, ',')) {
        std::string k = d2d::toLower(trim(t));
        if (!k.empty()) r.push_back(tableId(k));
    }
    return r;
}

}  // namespace

int PathGraph::index(const std::string& id) const {
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

PathGraph impactPath(const Analysis& a, const std::string& lang, const PathOptions& opt) {
    PathGraph g;
    std::map<std::string, int> idx;
    std::set<std::pair<int, int>> edgeSet;
    auto addNode = [&](PathNode n) {
        auto it = idx.find(n.id);
        if (it != idx.end()) return it->second;
        int i = static_cast<int>(g.nodes.size());
        idx[n.id] = i;
        g.nodes.push_back(std::move(n));
        return i;
    };
    auto addEdge = [&](int from, int to, const std::string& kind, Level level) {
        if (from < 0 || to < 0 || from == to) return;
        if (!edgeSet.insert({from, to}).second) {
            for (auto& e : g.edges) {
                if (e.from == from && e.to == to) {
                    if (kind == "broken") e.kind = kind;
                    e.level = std::max(e.level, level);
                }
            }
            return;
        }
        g.edges.push_back({from, to, kind, level});
    };

    // Entities that will fail at run time, and why.
    std::map<std::string, std::vector<std::string>> fails;
    std::set<std::string> hit;
    for (const auto& im : a.impacted) hit.insert(im.id);
    std::vector<std::pair<std::string, std::string>> brokenEdges;  // table -> reader
    for (const auto& b : a.broken) {
        std::string why = brokenShort(b, a, lang);
        std::vector<std::string> who = b.readers;
        // A dropped column or value: the entities defined in the files that still use it.
        for (const auto& u : b.uses) {
            std::string path = stripLine(u.file);
            std::string best;
            for (const auto& id : hit) {
                const Entity* e = a.entity(id);
                if (!e || id == b.table) continue;
                if (std::find(e->files.begin(), e->files.end(), path) == e->files.end()) continue;
                // A DAG runs the query; a table is written by it. Prefer the DAG.
                if (best.empty() || (e->kind == "dag" && a.entity(best)->kind != "dag")) best = id;
            }
            // The file of a table is the query that writes it: the DAG that runs the query fails,
            // when one DAG writes the table.
            if (!best.empty() && a.entity(best)->kind != "dag") {
                std::vector<std::string> writers;
                for (const auto& e : a.impactEdges) {
                    const Entity* w = a.entity(e.first);
                    if (e.second == best && w && w->kind == "dag") writers.push_back(e.first);
                }
                if (writers.size() == 1) best = writers[0];
            }
            if (!best.empty() && std::find(who.begin(), who.end(), best) == who.end()) who.push_back(best);
        }
        for (const auto& r : who) {
            auto& v = fails[r];
            if (std::find(v.begin(), v.end(), why) == v.end()) v.push_back(why);
            brokenEdges.push_back({b.table, r});
        }
    }

    auto recalc = recalcByTable(a);
    auto entityNode = [&](const std::string& id) {
        auto it = idx.find(id);
        if (it != idx.end()) return it->second;
        PathNode n;
        n.id = id;
        const Entity* e = a.entity(id);
        const Impacted* im = a.impact(id);
        n.kind = e ? e->kind : (startsWith(id, "dag:") ? "dag" : "table");
        n.title = a.label(id);
        if (e && e->kind == "dag") {
            n.sub = "DAG" + (e->schedule.empty() ? std::string() : " · " + e->schedule);
        } else if (e && e->kind == "table") {
            n.sub = e->role.empty() ? T(lang, "table", "таблица") : roleText(e->role, lang);
            n.final = e->role == "final";
        } else if (e) {
            n.sub = e->variant;
        }
        if (e) n.files = e->files;
        n.hop = im ? im->hop : 0;
        n.state = im && im->hop > 0 ? "reached" : "changed";
        n.level = im ? (im->hop == 0 ? ownLevel(a, *im) : im->level) : Level::Safe;
        auto f = fails.find(id);
        if (f != fails.end()) {
            n.state = "fails";
            n.level = Level::Breaking;
            for (const auto& w : f->second) n.lines.push_back({"× " + w, 3});
        }
        std::vector<const Change*> own;
        for (const auto& c : a.changes) {
            if (c.object == id) own.push_back(&c);
        }
        std::stable_sort(own.begin(), own.end(), [](const Change* x, const Change* y) { return x->level > y->level; });
        for (const Change* c : own) n.lines.push_back({plain(describeChange(*c, lang)), toneOf(c->level)});
        if (!own.empty() && n.state == "reached") n.state = "changed";
        for (const auto& r : recalc) {
            if (r.table != id) continue;
            std::string what = r.allRows ? T(lang, "all rows", "все строки") : join(r.columns, ", ");
            n.lines.push_back({"↻ " + T(lang, "recalculated: ", "пересчёт: ") + what, 2});
        }
        if (n.lines.empty() && im && im->hop > 0 && !im->causes.empty()) {
            std::vector<std::string> causes;
            for (const auto& c : im->causes) causes.push_back(a.label(c));
            n.lines.push_back({T(lang, "because of ", "из-за ") + join(causes, ", "), 4});
        }
        auto ow = a.ownersOf.find(id);
        if (ow != a.ownersOf.end()) n.owners = ow->second;
        return addNode(std::move(n));
    };

    // The merge request.
    PathNode mr;
    mr.id = "mr";
    mr.kind = "mr";
    mr.state = "mr";
    mr.title = "MR";
    mr.level = a.changes.empty() ? Level::Safe : a.verdict;
    mr.sub = plural(lang, a.changedFiles.size(), "file", "files", "файл", "файла", "файлов") + " · " +
             plural(lang, a.changes.size(), "change", "changes", "изменение", "изменения", "изменений");
    if (a.count(Level::Breaking) > 0)
        mr.lines.push_back({levelText(Level::Breaking, lang) + ": " + std::to_string(a.count(Level::Breaking)), 3});
    if (a.count(Level::Warning) > 0)
        mr.lines.push_back({levelText(Level::Warning, lang) + ": " + std::to_string(a.count(Level::Warning)), 2});
    if (a.count(Level::Safe) > 0) mr.lines.push_back({levelText(Level::Safe, lang) + ": " + std::to_string(a.count(Level::Safe)), 1});
    if (!a.broken.empty())
        mr.lines.push_back({T(lang, "broken links: ", "битых связей: ") + std::to_string(a.broken.size()), 3});
    const int root = addNode(mr);

    // Changed files and what they change.
    std::map<std::string, std::vector<const Change*>> byFile;
    std::vector<const Change*> noFile;
    for (const auto& c : a.changes) {
        std::string p = stripLine(c.file);
        if (!opt.files || p.empty()) noFile.push_back(&c);
        else byFile[p].push_back(&c);
    }
    for (auto& kv : byFile) {
        auto& list = kv.second;
        std::stable_sort(list.begin(), list.end(), [](const Change* x, const Change* y) { return x->level > y->level; });
        PathNode f;
        f.id = "file:" + kv.first;
        f.kind = "file";
        f.state = "file";
        size_t slash = kv.first.rfind('/');
        f.title = slash == std::string::npos ? kv.first : kv.first.substr(slash + 1);
        std::string dir = slash == std::string::npos ? std::string() : kv.first.substr(0, slash);
        f.sub = (dir.empty() ? std::string() : dir + " · ") +
                plural(lang, list.size(), "change", "changes", "изменение", "изменения", "изменений");
        f.files = {kv.first};
        for (const Change* c : list) {
            f.level = std::max(f.level, c->level);
            std::string obj = c->object == f.id ? std::string() : changeObject(a, *c);
            if (startsWith(c->object, "dag:")) obj = "DAG " + obj;
            f.lines.push_back({(obj.empty() ? std::string() : obj + ": ") + plain(describeChange(*c, lang)), toneOf(c->level)});
        }
        auto ow = a.ownersOf.find(f.id);
        if (ow != a.ownersOf.end()) f.owners = ow->second;
        int fi = addNode(std::move(f));
        addEdge(root, fi, "change", g.nodes[fi].level);
    }
    for (auto& kv : byFile) {
        int fi = idx["file:" + kv.first];
        for (const Change* c : kv.second) {
            for (const auto& t : changeTargets(*c)) {
                if (t == g.nodes[fi].id) continue;
                addEdge(fi, entityNode(t), "change", c->level);
            }
        }
    }
    for (const Change* c : noFile) {
        for (const auto& t : changeTargets(*c)) addEdge(root, entityNode(t), "change", c->level);
    }

    // Everything downstream, and the readers of broken links.
    for (const auto& im : a.impacted) entityNode(im.id);
    for (const auto& kv : fails) entityNode(kv.first);
    for (const auto& e : a.impactEdges) {
        auto f = idx.find(e.first), t = idx.find(e.second);
        if (f == idx.end() || t == idx.end()) continue;
        addEdge(f->second, t->second, "flow", g.nodes[f->second].level);
    }
    for (const auto& e : brokenEdges) addEdge(entityNode(e.first), entityNode(e.second), "broken", Level::Breaking);
    // A changed node without an incoming edge hangs from the MR.
    {
        std::vector<char> in(g.nodes.size(), 0);
        for (const auto& e : g.edges) in[e.to] = 1;
        for (size_t i = 1; i < g.nodes.size(); ++i) {
            if (!in[i] && g.nodes[i].state == "changed") addEdge(root, static_cast<int>(i), "change", g.nodes[i].level);
        }
    }
    // The level that flows along an edge: the worse of the source and of a broken link.
    for (auto& e : g.edges) {
        if (e.kind == "flow") e.level = g.nodes[e.from].level;
    }

    // Only problems: drop safe nodes.
    if (!opt.safeSeeds) {
        std::vector<int> keep(g.nodes.size(), -1);
        PathGraph h;
        for (size_t i = 0; i < g.nodes.size(); ++i) {
            if (i != static_cast<size_t>(root) && g.nodes[i].level == Level::Safe) continue;
            keep[i] = static_cast<int>(h.nodes.size());
            h.nodes.push_back(g.nodes[i]);
        }
        for (const auto& e : g.edges) {
            if (keep[e.from] < 0 || keep[e.to] < 0) continue;
            h.edges.push_back({keep[e.from], keep[e.to], e.kind, e.level});
        }
        g = std::move(h);
    }

    // Columns: the longest path from the MR. A DAG that reads the table it writes makes a cycle:
    // the edges back to a node on the current way are left out of the layering.
    const size_t n = g.nodes.size();
    std::vector<char> back(g.edges.size(), 0);
    {
        std::vector<std::vector<int>> out(n);
        for (size_t k = 0; k < g.edges.size(); ++k) out[static_cast<size_t>(g.edges[k].from)].push_back(static_cast<int>(k));
        std::vector<int> mark(n, 0);  // 0 new, 1 on the way, 2 done
        auto dfs = [&](int start) {
            std::vector<std::pair<int, size_t>> stack{{start, 0}};
            mark[static_cast<size_t>(start)] = 1;
            while (!stack.empty()) {
                auto& [v, next] = stack.back();
                const auto& list = out[static_cast<size_t>(v)];
                if (next >= list.size()) {
                    mark[static_cast<size_t>(v)] = 2;
                    stack.pop_back();
                    continue;
                }
                int k = list[next++];
                int u = g.edges[static_cast<size_t>(k)].to;
                if (mark[static_cast<size_t>(u)] == 1) back[static_cast<size_t>(k)] = 1;
                else if (mark[static_cast<size_t>(u)] == 0) {
                    mark[static_cast<size_t>(u)] = 1;
                    stack.push_back({u, 0});
                }
            }
        };
        for (size_t i = 0; i < n; ++i) {
            if (g.nodes[i].kind == "mr" && !mark[i]) dfs(static_cast<int>(i));
        }
        for (size_t i = 0; i < n; ++i) {
            if (!mark[i]) dfs(static_cast<int>(i));
        }
    }
    std::vector<int> layer(n, 0);
    {
        std::vector<int> indeg(n, 0);
        for (size_t k = 0; k < g.edges.size(); ++k) {
            if (!back[k]) ++indeg[static_cast<size_t>(g.edges[k].to)];
        }
        std::deque<int> q;
        for (size_t i = 0; i < n; ++i) {
            layer[i] = g.nodes[i].kind == "mr" ? 0 : 1;
            if (!indeg[i]) q.push_back(static_cast<int>(i));
        }
        while (!q.empty()) {
            int v = q.front();
            q.pop_front();
            for (size_t k = 0; k < g.edges.size(); ++k) {
                const auto& e = g.edges[k];
                if (back[k] || e.from != v) continue;
                layer[static_cast<size_t>(e.to)] = std::max(layer[static_cast<size_t>(e.to)], layer[static_cast<size_t>(v)] + 1);
                if (--indeg[static_cast<size_t>(e.to)] == 0) q.push_back(e.to);
            }
        }
    }
    int maxLayer = 0;
    for (size_t i = 0; i < n; ++i) {
        g.nodes[i].layer = layer[i];
        maxLayer = std::max(maxLayer, layer[i]);
    }

    // Card sizes.
    for (auto& nd : g.nodes) {
        size_t shown = std::min(nd.lines.size(), opt.maxLines);
        if (nd.lines.size() > opt.maxLines) ++shown;
        nd.w = kPathCardWidth;
        nd.h = kPathHeader + static_cast<double>(shown) * kPathLine + (shown ? 8 : 0);
    }

    // Order inside a column: by level, then barycenters of the neighbours (a few sweeps).
    std::vector<std::vector<int>> cols(static_cast<size_t>(maxLayer) + 1);
    for (size_t i = 0; i < n; ++i) cols[static_cast<size_t>(layer[i])].push_back(static_cast<int>(i));
    for (auto& c : cols) {
        std::stable_sort(c.begin(), c.end(), [&](int x, int y) {
            if (g.nodes[x].level != g.nodes[y].level) return g.nodes[x].level > g.nodes[y].level;
            return g.nodes[x].title < g.nodes[y].title;
        });
    }
    std::vector<double> pos(n, 0);
    auto setPos = [&]() {
        for (auto& c : cols) {
            for (size_t k = 0; k < c.size(); ++k) pos[static_cast<size_t>(c[k])] = static_cast<double>(k) / std::max<size_t>(c.size(), 1);
        }
    };
    std::vector<std::vector<int>> preds(n), succs(n);
    for (size_t k = 0; k < g.edges.size(); ++k) {
        if (back[k]) continue;
        preds[static_cast<size_t>(g.edges[k].to)].push_back(g.edges[k].from);
        succs[static_cast<size_t>(g.edges[k].from)].push_back(g.edges[k].to);
    }
    auto sweep = [&](bool down) {
        int from = down ? 1 : maxLayer - 1, to = down ? maxLayer + 1 : -1, step = down ? 1 : -1;
        for (int L = from; L != to; L += step) {
            auto& c = cols[static_cast<size_t>(L)];
            std::map<int, double> key;
            for (int v : c) {
                const auto& nb = down ? preds[static_cast<size_t>(v)] : succs[static_cast<size_t>(v)];
                double s = 0;
                int k = 0;
                for (int u : nb) {
                    s += pos[static_cast<size_t>(u)];
                    ++k;
                }
                key[v] = k ? s / k : pos[static_cast<size_t>(v)];
            }
            std::stable_sort(c.begin(), c.end(), [&](int x, int y) { return key[x] < key[y]; });
            for (size_t k = 0; k < c.size(); ++k) pos[static_cast<size_t>(c[k])] = static_cast<double>(k) / std::max<size_t>(c.size(), 1);
        }
    };
    setPos();
    for (int it = 0; it < 4; ++it) {
        sweep(true);
        sweep(false);
    }
    sweep(true);

    // Positions: x by column; y close to the neighbours on the left, without overlaps.
    std::vector<double> cy(n, 0);
    auto place = [&](std::vector<int>& c, const std::vector<std::vector<int>>& nb) {
        std::vector<double> want(c.size());
        for (size_t k = 0; k < c.size(); ++k) {
            const auto& list = nb[static_cast<size_t>(c[k])];
            double s = 0;
            int m = 0;
            for (int u : list) {
                if (g.nodes[static_cast<size_t>(u)].h == 0) continue;
                s += cy[static_cast<size_t>(u)];
                ++m;
            }
            want[k] = m ? s / m : -1;
        }
        // Stack in order, then let every card move toward its wanted center without overlaps.
        double y = 0;
        for (size_t k = 0; k < c.size(); ++k) {
            PathNode& nd = g.nodes[static_cast<size_t>(c[k])];
            nd.y = want[k] >= 0 ? std::max(y, want[k] - nd.h / 2) : y;
            y = nd.y + nd.h + kPathRowGap;
        }
        auto relax = [&](size_t k) {
            PathNode& nd = g.nodes[static_cast<size_t>(c[k])];
            double ideal = want[k] >= 0 ? want[k] - nd.h / 2 : nd.y;
            double lo = -1e18, hi = 1e18;
            if (k > 0) {
                const PathNode& p = g.nodes[static_cast<size_t>(c[k - 1])];
                lo = p.y + p.h + kPathRowGap;
            }
            if (k + 1 < c.size()) hi = g.nodes[static_cast<size_t>(c[k + 1])].y - kPathRowGap - nd.h;
            nd.y = lo > hi ? lo : std::min(std::max(ideal, lo), hi);
        };
        for (int it = 0; it < 6; ++it) {
            for (size_t k = c.size(); k-- > 0;) relax(k);
            for (size_t k = 0; k < c.size(); ++k) relax(k);
        }
        for (int v : c) cy[static_cast<size_t>(v)] = g.nodes[static_cast<size_t>(v)].y + g.nodes[static_cast<size_t>(v)].h / 2;
    };
    std::vector<double> heights(n);
    for (size_t i = 0; i < n; ++i) heights[i] = g.nodes[i].h;
    // Mark the sizes as "not placed yet" for the wanted centers.
    for (auto& nd : g.nodes) nd.h = 0;
    for (int L = 0; L <= maxLayer; ++L) {
        auto& c = cols[static_cast<size_t>(L)];
        for (int v : c) g.nodes[static_cast<size_t>(v)].h = heights[static_cast<size_t>(v)];
        place(c, preds);
    }
    // The MR goes to the middle of what it changes.
    if (!cols.empty() && cols.size() > 1) place(cols[0], succs);

    double minY = 1e18, maxY = 0;
    for (auto& nd : g.nodes) minY = std::min(minY, nd.y);
    if (n == 0) minY = 0;
    for (auto& nd : g.nodes) {
        nd.y -= minY;
        nd.x = nd.layer * (kPathCardWidth + kPathColumnGap);
        maxY = std::max(maxY, nd.y + nd.h);
    }
    g.width = (maxLayer + 1) * kPathCardWidth + maxLayer * kPathColumnGap;
    g.height = maxY;
    return g;
}

void pathThrough(const PathGraph& g, int i, std::vector<char>& nodes, std::vector<char>& edges) {
    const size_t n = g.nodes.size();
    std::vector<char> up(n, 0), down(n, 0);
    if (i < 0 || static_cast<size_t>(i) >= n) {
        nodes.assign(n, 0);
        edges.assign(g.edges.size(), 0);
        return;
    }
    std::vector<std::vector<int>> in(n), out(n);
    for (const auto& e : g.edges) {
        in[static_cast<size_t>(e.to)].push_back(e.from);
        out[static_cast<size_t>(e.from)].push_back(e.to);
    }
    auto walk = [&](std::vector<char>& mark, const std::vector<std::vector<int>>& adj) {
        std::deque<int> q{i};
        mark[static_cast<size_t>(i)] = 1;
        while (!q.empty()) {
            int v = q.front();
            q.pop_front();
            for (int u : adj[static_cast<size_t>(v)]) {
                if (mark[static_cast<size_t>(u)]) continue;
                mark[static_cast<size_t>(u)] = 1;
                q.push_back(u);
            }
        }
    };
    walk(up, in);
    walk(down, out);
    nodes.assign(n, 0);
    for (size_t k = 0; k < n; ++k) nodes[k] = up[k] || down[k];
    edges.assign(g.edges.size(), 0);
    for (size_t k = 0; k < g.edges.size(); ++k) {
        const auto& e = g.edges[k];
        edges[k] = (up[static_cast<size_t>(e.from)] && up[static_cast<size_t>(e.to)]) ||
                   (down[static_cast<size_t>(e.from)] && down[static_cast<size_t>(e.to)]);
    }
}

std::vector<int> pathTo(const PathGraph& g, int t) {
    const size_t n = g.nodes.size();
    if (t < 0 || static_cast<size_t>(t) >= n) return {};
    std::vector<std::vector<int>> in(n);
    for (size_t k = 0; k < g.edges.size(); ++k) in[static_cast<size_t>(g.edges[k].to)].push_back(static_cast<int>(k));
    std::vector<int> chain{t};
    std::vector<char> used(n, 0);
    used[static_cast<size_t>(t)] = 1;
    int cur = t;
    auto rank = [&](const PathEdge& x) {
        return std::make_tuple(static_cast<int>(std::max(x.level, g.nodes[static_cast<size_t>(x.from)].level)),
                               x.kind == "broken" ? 1 : 0, g.nodes[static_cast<size_t>(x.from)].layer);
    };
    while (g.nodes[static_cast<size_t>(cur)].kind != "mr") {
        int best = -1;
        for (int k : in[static_cast<size_t>(cur)]) {
            const auto& e = g.edges[static_cast<size_t>(k)];
            if (used[static_cast<size_t>(e.from)]) continue;
            if (best < 0 || rank(e) > rank(g.edges[static_cast<size_t>(best)])) best = k;
        }
        if (best < 0) break;
        cur = g.edges[static_cast<size_t>(best)].from;
        used[static_cast<size_t>(cur)] = 1;
        chain.push_back(cur);
    }
    std::reverse(chain.begin(), chain.end());
    return chain;
}

std::vector<std::vector<int>> pathChains(const PathGraph& g, size_t max) {
    const size_t n = g.nodes.size();
    std::vector<char> hasOut(n, 0);
    for (const auto& e : g.edges) hasOut[static_cast<size_t>(e.from)] = 1;
    std::vector<int> targets;
    for (size_t i = 0; i < n; ++i) {
        if (g.nodes[i].final) targets.push_back(static_cast<int>(i));
    }
    if (targets.empty()) {
        for (size_t i = 0; i < n; ++i) {
            if (!hasOut[i] && g.nodes[i].kind != "mr" && g.nodes[i].kind != "file") targets.push_back(static_cast<int>(i));
        }
    }
    std::stable_sort(targets.begin(), targets.end(), [&](int x, int y) {
        if (g.nodes[x].level != g.nodes[y].level) return g.nodes[x].level > g.nodes[y].level;
        return g.nodes[x].title < g.nodes[y].title;
    });
    std::vector<std::vector<int>> chains;
    std::set<std::vector<int>> seen;
    for (int t : targets) {
        if (chains.size() >= max) break;
        std::vector<int> chain = pathTo(g, t);
        if (seen.insert(chain).second) chains.push_back(chain);
    }
    return chains;
}

namespace {

std::string mermaidText(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (c == '"') r += "#quot;";
        else if (c == '<') r += "#lt;";
        else if (c == '>') r += "#gt;";
        else r += c;
    }
    return r;
}

// Class of a node for the colors: mr, file, changed-<level>, fails, reached-<level>.
std::string nodeClass(const PathNode& n) {
    if (n.state == "mr" || n.state == "file" || n.state == "fails") return n.state;
    return n.state + "-" + levelName(n.level);
}

size_t utf8Len(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

std::string elide(const std::string& s, size_t maxChars) {
    if (utf8Len(s) <= maxChars) return s;
    std::string r;
    size_t n = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if ((c & 0xC0) != 0x80) {
            if (n + 1 >= maxChars) break;
            ++n;
        }
        r += s[i];
    }
    return r + "…";
}

std::string xml(const std::string& s) {
    std::string r;
    for (char c : s) {
        switch (c) {
            case '&': r += "&amp;"; break;
            case '<': r += "&lt;"; break;
            case '>': r += "&gt;"; break;
            case '"': r += "&quot;"; break;
            default: r += c;
        }
    }
    return r;
}

std::string num(double v) {
    std::ostringstream o;
    o << std::round(v * 10) / 10;
    return o.str();
}

}  // namespace

std::string renderMermaid(const PathGraph& g, const std::string& lang) {
    if (g.nodes.size() < 2 || g.nodes.size() > 80) return {};
    std::ostringstream o;
    o << "```mermaid\nflowchart LR\n";
    std::map<std::string, std::vector<std::string>> classes;
    for (size_t i = 0; i < g.nodes.size(); ++i) {
        const PathNode& n = g.nodes[i];
        std::string id = "n" + std::to_string(i);
        std::string label = mermaidText(n.title);
        std::string sub = n.sub;
        if (n.state == "fails") sub = T(lang, "fails", "упадёт") + (sub.empty() ? "" : " · " + sub);
        if (!sub.empty()) label += "<br/><small>" + mermaidText(sub) + "</small>";
        std::string open = "[\"", close = "\"]";
        if (n.kind == "mr") open = "([\"", close = "\"])";
        else if (n.kind == "table") open = "[(\"", close = "\")]";
        else if (n.kind == "dag") open = "[[\"", close = "\"]]";
        o << "  " << id << open << label << close << "\n";
        classes[nodeClass(n)].push_back(id);
        if (n.final) classes["final"].push_back(id);
    }
    for (const auto& e : g.edges) {
        std::string a = "n" + std::to_string(e.from), b = "n" + std::to_string(e.to);
        if (e.kind == "broken") o << "  " << a << " -. ✕ .-> " << b << "\n";
        else o << "  " << a << " --> " << b << "\n";
    }
    o << "  classDef mr fill:#ddf4ff,stroke:#0969da,color:#0550ae\n"
         "  classDef file fill:#f6f8fa,stroke:#8c959f,color:#1f2328\n"
         "  classDef changed-breaking fill:#ffebe9,stroke:#cf222e,color:#1f2328,stroke-width:2px\n"
         "  classDef changed-warning fill:#fff8c5,stroke:#9a6700,color:#1f2328,stroke-width:2px\n"
         "  classDef changed-safe fill:#dafbe1,stroke:#1a7f37,color:#1f2328,stroke-width:2px\n"
         "  classDef fails fill:#ffebe9,stroke:#cf222e,color:#a40e26,stroke-width:3px,stroke-dasharray:5 3\n"
         "  classDef reached-breaking fill:#fff1e5,stroke:#bc4c00,color:#1f2328\n"
         "  classDef reached-warning fill:#fffbdd,stroke:#bf8700,color:#1f2328\n"
         "  classDef reached-safe fill:#f6f8fa,stroke:#8c959f,color:#1f2328\n"
         "  classDef final font-weight:bold,stroke-width:3px\n";
    for (const auto& kv : classes) o << "  class " << join(kv.second, ",") << " " << kv.first << "\n";
    o << "```\n";
    return o.str();
}

std::string renderPathSvg(const PathGraph& g, const std::string& lang, const std::string& theme, bool interactive) {
    if (g.nodes.empty()) return {};
    const double pad = 12;
    std::ostringstream o;
    o << "<div class=\"pathwrap\"><svg class=\"pathsvg\" xmlns=\"http://www.w3.org/2000/svg\" width=\"" << num(g.width + 2 * pad)
      << "\" height=\"" << num(g.height + 2 * pad) << "\" viewBox=\"" << num(-pad) << " " << num(-pad) << " "
      << num(g.width + 2 * pad) << " " << num(g.height + 2 * pad) << "\">\n";
    struct Pal {
        const char *card, *text, *muted, *edge, *red, *redBg, *org, *orgBg, *yel, *yelBg, *grn, *grnBg, *blue, *blueBg, *file;
    };
    const Pal light{"#ffffff", "#1f2328", "#656d76", "#afb8c1", "#cf222e", "#ffebe9", "#bc4c00", "#fff1e5", "#9a6700", "#fff8c5",
                    "#1a7f37", "#dafbe1", "#0969da", "#ddf4ff", "#f6f8fa"};
    const Pal dark{"#161b22", "#e6edf3", "#8d96a0", "#484f58", "#ff7b72", "#3c1618", "#ffa657", "#3d1d00", "#e3b341", "#3b2a00",
                   "#56d364", "#0f3d1e", "#4493f8", "#0c2d6b", "#21262d"};
    auto css = [](const Pal& p) {
        std::ostringstream c;
        c << ".pc rect.box { fill: " << p.card << "; stroke: " << p.edge << "; }\n"
          << ".pc .t { fill: " << p.text << "; } .pc .s, .pc .tone4 { fill: " << p.muted << "; }\n"
          << ".pc .tone0 { fill: " << p.text << "; } .pc .tone1 { fill: " << p.grn << "; } .pc .tone2 { fill: " << p.yel
          << "; } .pc .tone3 { fill: " << p.red << "; }\n"
          << ".pc.mr rect.box { fill: " << p.blueBg << "; stroke: " << p.blue << "; } .pc.mr .bar { fill: " << p.blue << "; }\n"
          << ".pc.file rect.box { fill: " << p.file << "; } .pc.file .bar { fill: " << p.muted << "; }\n"
          << ".pc.changed-breaking rect.box, .pc.fails rect.box { fill: " << p.redBg << "; stroke: " << p.red << "; }\n"
          << ".pc.changed-breaking .bar, .pc.fails .bar, .pc .pill.p3 { fill: " << p.red << "; }\n"
          << ".pc.changed-warning rect.box { fill: " << p.yelBg << "; stroke: " << p.yel << "; } .pc.changed-warning .bar, .pc .pill.p2 { fill: "
          << p.yel << "; }\n"
          << ".pc.changed-safe rect.box { fill: " << p.grnBg << "; stroke: " << p.grn << "; } .pc.changed-safe .bar, .pc .pill.p1 { fill: "
          << p.grn << "; }\n"
          << ".pc.reached-breaking rect.box { fill: " << p.orgBg << "; stroke: " << p.org << "; } .pc.reached-breaking .bar, .pc .pill.p5 { fill: "
          << p.org << "; }\n"
          << ".pc.reached-warning .bar { fill: " << p.yel << "; } .pc.reached-safe .bar { fill: " << p.edge << "; }\n"
          << ".pc .pill.p6 { fill: " << p.blue << "; } .pc .pt { fill: " << p.card << "; }\n"
          << ".pe { stroke: " << p.edge << "; } .pe.l2 { stroke: " << p.yel << "; } .pe.l3 { stroke: " << p.org << "; } .pe.broken { stroke: "
          << p.red << "; }\n"
          << ".ah { fill: " << p.edge << "; } .ah.l2 { fill: " << p.yel << "; } .ah.l3 { fill: " << p.org << "; } .ah.broken { fill: "
          << p.red << "; }\n"
          << ".px { fill: " << p.red << "; }\n";
        return c.str();
    };
    o << "<style>\n.pathwrap { overflow-x: auto; border: 1px solid rgba(128,128,128,0.25); border-radius: 8px; padding: 6px; }\n"
      << ".pathsvg text { font-family: \"Segoe UI\", -apple-system, Arial, sans-serif; }\n"
      << ".pathsvg .t { font-size: 12.5px; font-weight: 600; } .pathsvg .s { font-size: 10.5px; } .pathsvg .ln { font-size: 11px; }\n"
      << ".pathsvg .pt { font-size: 9.5px; font-weight: 700; }\n"
      << ".pe { fill: none; stroke-width: 1.6; } .pe.broken { stroke-width: 2.2; stroke-dasharray: 6 4; }\n"
      << ".pc rect.box { stroke-width: 1.2; } .pc.final rect.box { stroke-width: 2.6; } .pc.fails rect.box { stroke-width: 2.4; stroke-dasharray: 6 3; }\n"
      << ".pc { cursor: " << (interactive ? "pointer" : "default") << "; }\n"
      << ".pathsvg.sel .pc.dim, .pathsvg.sel .pe.dim, .pathsvg.sel .ah.dim, .pathsvg.sel .px.dim { opacity: 0.15; }\n"
      << ".pc.on rect.box { stroke-width: 3; }\n";
    if (theme == "dark") {
        o << css(dark);
    } else {
        o << css(light);
        if (theme == "auto") o << "@media (prefers-color-scheme: dark) {\n" << css(dark) << "}\n";
    }
    o << "</style>\n";

    // Edges first, under the cards.
    for (size_t k = 0; k < g.edges.size(); ++k) {
        const auto& e = g.edges[k];
        const PathNode& a = g.nodes[static_cast<size_t>(e.from)];
        const PathNode& b = g.nodes[static_cast<size_t>(e.to)];
        double x1 = a.x + a.w, y1 = a.y + a.h / 2, x2 = b.x - 7, y2 = b.y + b.h / 2;
        double dx = std::max(40.0, (x2 - x1) / 2);
        if (x2 <= x1) {
            x1 = a.x + a.w / 2;
            y1 = a.y + a.h;
            dx = 60;
        }
        std::string cls = e.kind == "broken" ? "broken" : e.level == Level::Breaking ? "l3" : e.level == Level::Warning ? "l2" : "l1";
        o << "<path class=\"pe " << cls << "\" data-f=\"" << e.from << "\" data-t=\"" << e.to << "\" d=\"M" << num(x1) << ","
          << num(y1) << " C" << num(x1 + dx) << "," << num(y1) << " " << num(x2 - dx) << "," << num(y2) << " " << num(x2) << ","
          << num(y2) << "\"/>\n";
        o << "<path class=\"ah " << cls << "\" data-f=\"" << e.from << "\" data-t=\"" << e.to << "\" d=\"M" << num(x2 + 7) << ","
          << num(y2) << " L" << num(x2) << "," << num(y2 - 4.5) << " L" << num(x2) << "," << num(y2 + 4.5) << " z\"/>\n";
        if (e.kind == "broken") {
            double mx = (x1 + x2) / 2, my = (y1 + y2) / 2;
            o << "<g class=\"px\" data-f=\"" << e.from << "\" data-t=\"" << e.to << "\"><circle cx=\"" << num(mx) << "\" cy=\""
              << num(my) << "\" r=\"8\"/><text x=\"" << num(mx) << "\" y=\"" << num(my + 4) << "\" text-anchor=\"middle\" "
              << "font-size=\"11\" font-weight=\"700\" fill=\"#ffffff\">×</text></g>\n";
        }
    }
    for (size_t i = 0; i < g.nodes.size(); ++i) {
        const PathNode& n = g.nodes[i];
        std::string pill;
        int pillTone = 0;
        if (n.state == "fails") pill = T(lang, "FAILS", "УПАДЁТ"), pillTone = 3;
        else if (n.state == "changed") pill = levelText(n.level, lang), pillTone = toneOf(n.level);
        else if (n.state == "reached" && n.final) pill = T(lang, "MART", "ВИТРИНА"), pillTone = n.level == Level::Breaking ? 5 : 6;
        else if (n.state == "reached") pill = (ru(lang) ? "шаг " : "hop ") + std::to_string(n.hop), pillTone = n.level == Level::Breaking ? 5 : 2;
        std::string tip = n.title + (n.sub.empty() ? "" : "\n" + n.sub);
        for (const auto& l : n.lines) tip += "\n" + l.text;
        if (!n.owners.empty()) tip += "\n" + T(lang, "Owners: ", "Владельцы: ") + join(n.owners, " ");
        o << "<g class=\"pc " << nodeClass(n) << (n.final ? " final" : "") << "\" data-i=\"" << i << "\"><title>" << xml(tip)
          << "</title>";
        o << "<rect class=\"box\" x=\"" << num(n.x) << "\" y=\"" << num(n.y) << "\" width=\"" << num(n.w) << "\" height=\""
          << num(n.h) << "\" rx=\"8\"/>";
        o << "<rect class=\"bar\" x=\"" << num(n.x + 1) << "\" y=\"" << num(n.y + 6) << "\" width=\"4\" height=\"" << num(n.h - 12)
          << "\" rx=\"2\"/>";
        double pillW = pill.empty() ? 0 : utf8Len(pill) * 6.2 + 12;
        if (!pill.empty()) {
            double px = n.x + n.w - pillW - 8;
            o << "<rect class=\"pill p" << pillTone << "\" x=\"" << num(px) << "\" y=\"" << num(n.y + 8) << "\" width=\""
              << num(pillW) << "\" height=\"15\" rx=\"7.5\"/><text class=\"pt\" x=\"" << num(px + pillW / 2) << "\" y=\""
              << num(n.y + 19) << "\" text-anchor=\"middle\">" << xml(pill) << "</text>";
        }
        size_t titleChars = static_cast<size_t>(std::max(8.0, (n.w - 26 - pillW) / 7.3));
        o << "<text class=\"t\" x=\"" << num(n.x + 14) << "\" y=\"" << num(n.y + 20) << "\">" << xml(elide(n.title, titleChars))
          << "</text>";
        o << "<text class=\"s\" x=\"" << num(n.x + 14) << "\" y=\"" << num(n.y + 36) << "\">" << xml(elide(n.sub, 38)) << "</text>";
        size_t maxLines = n.h > kPathHeader ? static_cast<size_t>((n.h - kPathHeader - 8) / kPathLine + 0.5) : 0;
        bool more = n.lines.size() > maxLines;
        size_t shown = more && maxLines ? maxLines - 1 : std::min(maxLines, n.lines.size());
        for (size_t k = 0; k < shown; ++k) {
            o << "<text class=\"ln tone" << n.lines[k].tone << "\" x=\"" << num(n.x + 14) << "\" y=\""
              << num(n.y + kPathHeader + 12 + k * kPathLine) << "\">" << xml(elide(n.lines[k].text, 36)) << "</text>";
        }
        if (more && maxLines) {
            o << "<text class=\"ln tone4\" x=\"" << num(n.x + 14) << "\" y=\"" << num(n.y + kPathHeader + 12 + shown * kPathLine)
              << "\">" << xml(T(lang, "+ ", "+ ещё ") + std::to_string(n.lines.size() - shown) + T(lang, " more", "")) << "</text>";
        }
        o << "</g>\n";
    }
    o << "</svg></div>\n";
    if (interactive) {
        o << "<script>(function(){var s=document.currentScript.previousElementSibling.querySelector('svg');"
             "var E=[].map.call(s.querySelectorAll('path.pe'),function(p){return[+p.dataset.f,+p.dataset.t];});"
             "function walk(i,d){var m={};m[i]=1;var q=[i];while(q.length){var v=q.shift();E.forEach(function(e){"
             "var a=d?e[0]:e[1],b=d?e[1]:e[0];if(a===v&&!m[b]){m[b]=1;q.push(b);}});}return m;}"
             "var cur=-1;function clear(){s.classList.remove('sel');s.querySelectorAll('.dim,.on').forEach(function(x){"
             "x.classList.remove('dim');x.classList.remove('on');});cur=-1;}"
             "s.addEventListener('click',function(ev){var g=ev.target.closest('.pc');if(!g){clear();return;}"
             "var i=+g.dataset.i;if(i===cur){clear();return;}clear();cur=i;var u=walk(i,false),d=walk(i,true);"
             "s.classList.add('sel');g.classList.add('on');s.querySelectorAll('.pc').forEach(function(x){var k=+x.dataset.i;"
             "if(!u[k]&&!d[k])x.classList.add('dim');});s.querySelectorAll('[data-f]').forEach(function(x){var f=+x.dataset.f,"
             "t=+x.dataset.t;if(!((u[f]&&u[t])||(d[f]&&d[t])))x.classList.add('dim');});});})();</script>\n";
    }
    return o.str();
}

}  // namespace imp
