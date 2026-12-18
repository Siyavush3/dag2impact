// SPDX-License-Identifier: MIT
// The pages are drawn by the dag2drawio renderer (unchanged); the colors of the
// blast radius are then set in the styles of the cells.
#include "drawio.hpp"

#include <algorithm>
#include <cstdlib>
#include <sstream>

#include "render.hpp"
#include "report.hpp"
#include "util.hpp"

namespace imp {

using d2d::Graph;
using d2d::Node;
using d2d::NodeKind;
using d2d::startsWith;

namespace {

const ZoneColor kChangedBreaking{"#F8CECC", "#B85450", "#000000"};
const ZoneColor kChangedWarning{"#F8CECC", "#B85450", "#000000"};
const ZoneColor kChangedSafe{"#D5E8D4", "#82B366", "#000000"};
const ZoneColor kHop1{"#FFE6CC", "#D79B00", "#000000"};
const ZoneColor kHop2{"#FFF2CC", "#D6B656", "#000000"};
const ZoneColor kNone{"#F5F5F5", "#C8C8C8", "#9A9A9A"};

std::string tr(const std::string& lang, const char* en, const char* ru) { return lang == "ru" ? ru : en; }

// Sets key=value in a draw.io style, replacing the old value.
std::string setStyle(std::string style, const std::string& key, const std::string& value) {
    std::string k = key + "=";
    size_t pos = 0;
    while ((pos = style.find(k, pos)) != std::string::npos) {
        if (pos == 0 || style[pos - 1] == ';') {
            size_t end = style.find(';', pos);
            style.replace(pos, end == std::string::npos ? std::string::npos : end - pos, k + value);
            return style;
        }
        pos += k.size();
    }
    if (!style.empty() && style.back() != ';') style += ';';
    return style + k + value + ";";
}

std::string attr(const std::string& tag, const std::string& name) {
    std::string k = " " + name + "=\"";
    size_t p = tag.find(k);
    if (p == std::string::npos) return {};
    p += k.size();
    size_t e = tag.find('"', p);
    return e == std::string::npos ? std::string() : tag.substr(p, e - p);
}

std::string replaceAttr(const std::string& tag, const std::string& name, const std::string& value) {
    std::string k = " " + name + "=\"";
    size_t p = tag.find(k);
    if (p == std::string::npos) return tag;
    p += k.size();
    size_t e = tag.find('"', p);
    if (e == std::string::npos) return tag;
    return tag.substr(0, p) + value + tag.substr(e);
}

std::string xmlUnescape(std::string s) {
    s = d2d::replaceAll(s, "&quot;", "\"");
    s = d2d::replaceAll(s, "&lt;", "<");
    s = d2d::replaceAll(s, "&gt;", ">");
    return d2d::replaceAll(s, "&amp;", "&");
}

Graph filterPage(const Graph& g, const Analysis& a) {
    std::set<std::string> keep;
    for (const auto& n : g.nodes()) {
        if (d2d::isContainer(n.kind) && n.kind != NodeKind::Dag) continue;
        std::string e = entityOfNode(g, n);
        if (!e.empty() && a.impact(e)) keep.insert(n.id);
    }
    // Containers of kept nodes.
    std::vector<std::string> todo(keep.begin(), keep.end());
    while (!todo.empty()) {
        std::string id = todo.back();
        todo.pop_back();
        const Node* n = g.find(id);
        if (n && !n->parent.empty() && keep.insert(n->parent).second) todo.push_back(n->parent);
    }
    Graph out;
    out.name = g.name;
    for (const auto& n : g.nodes()) {
        if (!keep.count(n.id)) continue;
        Node& c = out.addNode(n.id, n.kind, n.label);
        c = n;
    }
    for (const auto& e : g.edges()) {
        if (keep.count(e.from) && keep.count(e.to)) out.addEdge(e.from, e.to, e.kind, e.label, e.tooltip);
    }
    return out;
}

std::string legendCells(int page, double x, const std::string& lang) {
    struct Row {
        ZoneColor c;
        std::string text;
    };
    std::vector<Row> rows = {{kChangedBreaking, tr(lang, "Changed", "Изменено")},
                             {kChangedSafe, tr(lang, "Changed, safe", "Изменено, безопасно")},
                             {kHop1, tr(lang, "1 hop downstream", "1 шаг ниже")},
                             {kHop2, tr(lang, "2+ hops downstream", "2+ шага ниже")},
                             {kNone, tr(lang, "Not affected", "Не задето")}};
    std::ostringstream o;
    std::string lid = "p" + std::to_string(page) + "impactLegend";
    double h = 40 + 34.0 * static_cast<double>(rows.size());
    o << "        <mxCell id=\"" << lid << "\" value=\"" << d2d::xmlEscape(tr(lang, "Blast radius", "Радиус поражения"))
      << "\" style=\"swimlane;html=1;startSize=30;rounded=1;arcSize=4;fillColor=#FFFFFF;strokeColor=#BBBBBB;"
         "swimlaneFillColor=#FFFFFF;fontStyle=1;container=1;collapsible=1;\" vertex=\"1\" parent=\"1\">\n"
      << "          <mxGeometry x=\"" << x << "\" y=\"70\" width=\"200\" height=\"" << h << "\" as=\"geometry\" />\n"
      << "        </mxCell>\n";
    double y = 40;
    int i = 0;
    for (const auto& r : rows) {
        o << "        <mxCell id=\"" << lid << i++ << "\" value=\"" << d2d::xmlEscape(r.text)
          << "\" style=\"rounded=1;whiteSpace=wrap;html=1;arcSize=14;fontSize=11;fillColor=" << r.c.fill
          << ";strokeColor=" << r.c.stroke << ";fontColor=" << r.c.font << ";\" vertex=\"1\" parent=\"" << lid << "\">\n"
          << "          <mxGeometry x=\"12\" y=\"" << y << "\" width=\"176\" height=\"26\" as=\"geometry\" />\n"
          << "        </mxCell>\n";
        y += 34;
    }
    return o.str();
}

}  // namespace

ZoneColor zoneColor(const Impacted* im) {
    if (!im) return kNone;
    if (im->hop == 0) {
        if (im->level == Level::Safe) return kChangedSafe;
        return im->level == Level::Breaking ? kChangedBreaking : kChangedWarning;
    }
    return im->hop == 1 ? kHop1 : kHop2;
}

Graph impactGraph(const Analysis& a, const std::string& lang) {
    Graph g;
    g.name = tr(lang, "Blast radius", "Радиус поражения");
    std::set<std::string> ids;
    for (const auto& im : a.impacted) ids.insert(im.id);
    for (const auto& b : a.broken) {
        ids.insert(b.table);
        for (const auto& r : b.readers) ids.insert(r);
    }
    // Changes of each entity, for the tooltip.
    std::map<std::string, std::vector<std::string>> notes;
    for (const auto& c : a.changes) {
        std::string text = std::string(levelEmoji(c.level)) + " " + describeChange(c, lang);
        if (!startsWith(c.object, "file:")) {
            notes[c.object].push_back(text);
            continue;
        }
        for (const auto& t : d2d::split(c.table, ',')) notes[tableId(d2d::toLower(d2d::trim(t)))].push_back(text);
    }
    for (const auto& im : a.impacted) {
        const Entity* e = a.entity(im.id);
        Node* n = nullptr;
        if (e && e->kind == "dag") {
            n = &g.addNode(im.id, NodeKind::Pipeline, e->label);
            if (!e->schedule.empty()) n->subtitle = tr(lang, "schedule: ", "расписание: ") + e->schedule;
        } else if (e && e->kind == "table") {
            n = &g.addNode(im.id, NodeKind::Table, e->label);
            n->variant = e->role;
            std::vector<std::string> sub;
            if (!e->role.empty()) sub.push_back(roleText(e->role, lang));
            sub.push_back(im.hop == 0 ? tr(lang, "changed", "изменено")
                                      : tr(lang, "hop ", "шаг ") + std::to_string(im.hop));
            n->subtitle = d2d::join(sub, " · ");
        } else {
            n = &g.addNode(im.id, NodeKind::External, a.label(im.id));
            if (e) n->variant = e->variant;
        }
        std::vector<std::string> tip;
        for (const auto& x : notes[im.id]) tip.push_back(x);
        if (im.hop > 0) tip.push_back(tr(lang, "reached from ", "через ") + a.label(im.via));
        auto ow = a.ownersOf.find(im.id);
        if (ow != a.ownersOf.end()) tip.push_back(tr(lang, "owners: ", "владельцы: ") + d2d::join(ow->second, " "));
        n->tooltip = d2d::replaceAll(d2d::join(tip, "\n"), "`", "");
        if (e) n->files = e->files;
    }
    for (const auto& id : ids) {
        if (g.has(id)) continue;
        const Entity* e = a.entity(id);
        Node& n = g.addNode(id, e && e->kind == "dag" ? NodeKind::Pipeline : NodeKind::Table, a.label(id));
        if (e && e->kind == "table") n.variant = e->role;
    }
    auto edgeKind = [](const std::string& from, const std::string& to) {
        bool ft = startsWith(from, "tbl:"), tt = startsWith(to, "tbl:");
        if (ft && tt) return d2d::EdgeKind::Lineage;
        if (ft) return d2d::EdgeKind::TaskRead;
        if (tt) return d2d::EdgeKind::TaskWrite;
        return d2d::EdgeKind::CrossDag;
    };
    for (const auto& e : a.impactEdges) {
        if (g.has(e.first) && g.has(e.second)) g.addEdge(e.first, e.second, edgeKind(e.first, e.second));
    }
    for (const auto& im : a.impacted) {
        if (!im.via.empty() && g.has(im.via)) g.addEdge(im.via, im.id, edgeKind(im.via, im.id));
    }
    return g;
}

std::string renderImpactDrawio(const Analysis& a, bool impactOnly, const std::string& lang, bool leftToRight) {
    std::vector<Graph> pages;
    pages.push_back(impactGraph(a, lang));
    for (const auto& g : a.headPages) {
        if (impactOnly) {
            Graph f = filterPage(g, a);
            if (!f.empty()) pages.push_back(std::move(f));
        } else {
            pages.push_back(g);
        }
    }
    d2d::RenderOptions ro;
    ro.leftToRight = leftToRight;
    ro.legend = false;
    ro.generator = "dag2impact";
    std::string xml = d2d::renderDrawio(pages, ro);

    // Cell id -> entity id, per page ("p<page>n<index>").
    std::map<std::string, std::string> cellEntity;
    for (size_t p = 0; p < pages.size(); ++p) {
        const auto& nodes = pages[p].nodes();
        for (size_t i = 0; i < nodes.size(); ++i) {
            std::string e = p == 0 ? nodes[i].id : entityOfNode(pages[p], nodes[i]);
            cellEntity["p" + std::to_string(p + 1) + "n" + std::to_string(i)] = e;
        }
    }

    std::string out;
    out.reserve(xml.size() + 4096);
    std::string pendingId;
    int page = 0;
    double titleWidth = 420;
    size_t pos = 0;
    while (pos < xml.size()) {
        size_t lt = xml.find('<', pos);
        if (lt == std::string::npos) {
            out.append(xml, pos, std::string::npos);
            break;
        }
        out.append(xml, pos, lt - pos);
        size_t gt = xml.find('>', lt);
        if (gt == std::string::npos) {
            out.append(xml, lt, std::string::npos);
            break;
        }
        std::string tag = xml.substr(lt, gt - lt + 1);
        pos = gt + 1;
        if (startsWith(tag, "<diagram ")) {
            ++page;
            titleWidth = 420;
        } else if (startsWith(tag, "<UserObject ")) {
            pendingId = attr(tag, "id");
        } else if (startsWith(tag, "</root>")) {
            out += legendCells(page, titleWidth + 60, lang);
        } else if (startsWith(tag, "<mxCell ")) {
            std::string id = attr(tag, "id");
            if (id.empty()) id = pendingId;
            pendingId.clear();
            std::string style = xmlUnescape(attr(tag, "style"));
            if (id == "p" + std::to_string(page) + "title") {
                // The title is as wide as the content: the legend goes to its right.
                size_t g0 = xml.find("width=\"", pos);
                if (g0 != std::string::npos) titleWidth = std::atof(xml.c_str() + g0 + 7);
            }
            if (attr(tag, "vertex") == "1") {
                auto it = cellEntity.find(id);
                if (it != cellEntity.end() && !style.empty()) {
                    const Impacted* im = it->second.empty() ? nullptr : a.impact(it->second);
                    bool container = style.find("swimlane") != std::string::npos;
                    bool schemaBox = container && style.find("#DAE8FC") != std::string::npos;
                    if (!schemaBox && !(container && it->second.empty())) {
                        ZoneColor zc = zoneColor(im);
                        style = setStyle(style, "fillColor", zc.fill);
                        style = setStyle(style, "strokeColor", zc.stroke);
                        style = setStyle(style, "fontColor", zc.font);
                        if (im && im->hop == 0) style = setStyle(style, "strokeWidth", "2.5");
                        if (container) style = setStyle(style, "swimlaneFillColor", im ? "#FFFFFF" : "#FBFBFB");
                    } else if (!im) {
                        style = setStyle(style, "strokeColor", "#D0D0D0");
                    }
                    tag = replaceAttr(tag, "style", d2d::xmlEscape(style));
                }
            } else if (attr(tag, "edge") == "1") {
                auto s = cellEntity.find(attr(tag, "source"));
                auto t = cellEntity.find(attr(tag, "target"));
                const Impacted* is = s == cellEntity.end() ? nullptr : a.impact(s->second);
                const Impacted* it = t == cellEntity.end() ? nullptr : a.impact(t->second);
                if (is && it && s->second != t->second) {
                    style = setStyle(style, "strokeColor", zoneColor(it).stroke);
                    style = setStyle(style, "strokeWidth", "2");
                } else if (!(is && it)) {
                    style = setStyle(style, "strokeColor", "#D6D6D6");
                }
                tag = replaceAttr(tag, "style", d2d::xmlEscape(style));
            }
        }
        out += tag;
    }
    return out;
}

}  // namespace imp
