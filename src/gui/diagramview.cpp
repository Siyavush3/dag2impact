// SPDX-License-Identifier: MIT
#include "diagramview.hpp"

#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QPainter>
#include <QPainterPathStroker>
#include <QScrollBar>
#include <QSet>
#include <QStyleOptionGraphicsItem>
#include <QWheelEvent>
#include <QVector>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <functional>
#include <unordered_map>

#include "i18n.hpp"
#include "layout.hpp"
#include "render.hpp"

namespace gui {

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }

const QColor kSelect(0x1A, 0x73, 0xE8);
const QColor kMatch(0xFF, 0xC1, 0x07);

}  // namespace

// ---------------------------------------------------------------------------
// Node
// ---------------------------------------------------------------------------
class NodeItem : public QGraphicsItem {
public:
    NodeItem(const d2d::Node& n, const QRectF& rect, double header, int depth, const NodeColors* colors = nullptr)
        : rect_(rect), header_(header), id_(qs(n.id)), label_(qs(n.label)), subtitle_(qs(n.subtitle)),
          container_(d2d::isContainer(n.kind)), wrapSub_(n.kind == d2d::NodeKind::Pipeline) {
        d2d::NodeLook look = d2d::nodeLook(n);
        fill_ = QColor(look.fill);
        stroke_ = QColor(look.stroke);
        body_ = QColor(look.body);
        shape_ = look.shape;
        dashed_ = look.dashed;
        if (colors) {
            if (container_) {
                fill_ = colors->fill;
                body_ = colors->fill.lighter(112);
            } else {
                fill_ = colors->fill;
            }
            stroke_ = colors->stroke;
            text_ = colors->text;
            strong_ = colors->strong;
        }
        setFlag(ItemIsSelectable);
        setAcceptHoverEvents(true);
        setCursor(Qt::PointingHandCursor);
        setZValue(container_ ? depth : 1000 + depth);
        QString tip = "<b>" + label_.toHtmlEscaped() + "</b>";
        if (!subtitle_.isEmpty()) tip += "<br>" + subtitle_.toHtmlEscaped().replace("\n", "<br>");
        if (!n.tooltip.empty()) {
            QString t = qs(n.tooltip);
            if (t.size() > 600) t = t.left(600) + "...";
            tip += "<br><br>" + t.toHtmlEscaped().replace("\n", "<br>");
        }
        for (size_t i = 0; i < n.files.size() && i < 5; ++i) {
            tip += "<br><span style='color:#666'>" + qs(n.files[i]).toHtmlEscaped() + "</span>";
        }
        setToolTip(tip);
    }

    const QString& id() const { return id_; }
    const QString& label() const { return label_; }
    bool isContainer() const { return container_; }
    QRectF sceneBox() const { return mapRectToScene(rect_); }

    void setMatch(bool m) {
        if (match_ != m) {
            match_ = m;
            update();
        }
    }

    QRectF boundingRect() const override { return rect_.adjusted(-5, -5, 5, 5); }

    // Containers react only to their title bar, so dragging inside them pans the view.
    QPainterPath shape() const override {
        QPainterPath p;
        if (container_) {
            p.addRect(QRectF(rect_.left(), rect_.top(), rect_.width(), header_));
        } else {
            p.addRect(rect_);
        }
        return p;
    }

    void paint(QPainter* p, const QStyleOptionGraphicsItem*, QWidget*) override {
        p->setRenderHint(QPainter::Antialiasing);
        const bool selected = isSelected();
        if (match_) {
            p->setPen(QPen(kMatch, 5));
            p->setBrush(Qt::NoBrush);
            p->drawRoundedRect(rect_.adjusted(-3, -3, 3, 3), 8, 8);
        }
        QPen pen(selected ? kSelect : stroke_, selected ? 2.6 : strong_ ? 2.4 : 1.2);
        if (dashed_ && !selected) pen.setStyle(Qt::DashLine);
        p->setPen(pen);
        QRectF r = rect_;
        QRectF textRect = r.adjusted(8, 4, -8, -4);
        switch (shape_) {
            case d2d::Shape::Container: {
                p->setBrush(body_);
                p->drawRoundedRect(r, 6, 6);
                QPainterPath head;
                head.addRoundedRect(QRectF(r.left(), r.top(), r.width(), header_), 6, 6);
                QPainterPath clip;
                clip.addRect(QRectF(r.left(), r.top(), r.width(), header_));
                p->save();
                p->setPen(Qt::NoPen);
                p->setBrush(fill_);
                p->drawPath(head.intersected(clip));
                p->restore();
                p->drawLine(QPointF(r.left(), r.top() + header_), QPointF(r.right(), r.top() + header_));
                drawContainerTitle(p, QRectF(r.left() + 8, r.top(), r.width() - 16, header_));
                return;
            }
            case d2d::Shape::Cylinder: {
                const double e = 7;
                QPainterPath body;
                body.moveTo(r.left(), r.top() + e);
                body.lineTo(r.left(), r.bottom() - e);
                body.arcTo(QRectF(r.left(), r.bottom() - 2 * e, r.width(), 2 * e), 180, 180);
                body.lineTo(r.right(), r.top() + e);
                body.arcTo(QRectF(r.left(), r.top(), r.width(), 2 * e), 0, 180);
                body.closeSubpath();
                p->setBrush(fill_);
                p->drawPath(body);
                QPainterPath rim;
                rim.arcMoveTo(QRectF(r.left(), r.top(), r.width(), 2 * e), 180);
                rim.arcTo(QRectF(r.left(), r.top(), r.width(), 2 * e), 180, 180);
                p->setBrush(Qt::NoBrush);
                p->drawPath(rim);
                textRect = r.adjusted(8, 2 * e + 2, -8, -e);
                break;
            }
            case d2d::Shape::View:
                p->setBrush(fill_);
                p->drawRoundedRect(r, r.height() * 0.3, r.height() * 0.3);
                break;
            case d2d::Shape::Hexagon: {
                const double s = 14;
                QPolygonF poly;
                poly << QPointF(r.left() + s, r.top()) << QPointF(r.right() - s, r.top())
                     << QPointF(r.right(), r.center().y()) << QPointF(r.right() - s, r.bottom())
                     << QPointF(r.left() + s, r.bottom()) << QPointF(r.left(), r.center().y());
                p->setBrush(fill_);
                p->drawPolygon(poly);
                textRect = r.adjusted(s, 4, -s, -4);
                break;
            }
            case d2d::Shape::Document: {
                const double wave = r.height() * 0.15;
                QPainterPath doc;
                doc.moveTo(r.topLeft());
                doc.lineTo(r.topRight());
                doc.lineTo(r.right(), r.bottom() - wave);
                doc.cubicTo(QPointF(r.right() - r.width() * 0.25, r.bottom() - 2 * wave),
                            QPointF(r.left() + r.width() * 0.5, r.bottom() + wave), QPointF(r.left(), r.bottom() - wave));
                doc.closeSubpath();
                p->setBrush(fill_);
                p->drawPath(doc);
                textRect = r.adjusted(8, 4, -8, -wave);
                break;
            }
            case d2d::Shape::Parallelogram: {
                const double s = 12;
                QPolygonF poly;
                poly << QPointF(r.left() + s, r.top()) << r.topRight() << QPointF(r.right() - s, r.bottom())
                     << r.bottomLeft();
                p->setBrush(fill_);
                p->drawPolygon(poly);
                textRect = r.adjusted(s + 4, 4, -s - 4, -4);
                break;
            }
            case d2d::Shape::Note: {
                const double s = 12;
                QPolygonF poly;
                poly << r.topLeft() << QPointF(r.right() - s, r.top()) << QPointF(r.right(), r.top() + s)
                     << r.bottomRight() << r.bottomLeft();
                p->setBrush(fill_);
                p->drawPolygon(poly);
                p->drawLine(QPointF(r.right() - s, r.top()), QPointF(r.right() - s, r.top() + s));
                p->drawLine(QPointF(r.right() - s, r.top() + s), QPointF(r.right(), r.top() + s));
                break;
            }
            case d2d::Shape::Rounded:
            default:
                p->setBrush(fill_);
                p->drawRoundedRect(r, 9, 9);
                break;
        }
        drawLeafText(p, textRect);
    }

private:
    void drawContainerTitle(QPainter* p, const QRectF& r) {
        QFont f = p->font();
        f.setPixelSize(13);
        f.setBold(true);
        p->setFont(f);
        p->setPen(text_.isValid() ? text_ : QColor(0x22, 0x22, 0x22));
        QFontMetricsF fm(f);
        if (subtitle_.isEmpty()) {
            p->drawText(r, Qt::AlignCenter, fm.elidedText(label_, Qt::ElideRight, r.width()));
            return;
        }
        QRectF top(r.left(), r.top() + 4, r.width(), r.height() * 0.55 - 2);
        p->drawText(top, Qt::AlignHCenter | Qt::AlignBottom, fm.elidedText(label_, Qt::ElideRight, r.width()));
        QFont s = f;
        s.setBold(false);
        s.setPixelSize(10);
        p->setFont(s);
        p->setPen(text_.isValid() ? text_.lighter(text_.lightness() > 120 ? 100 : 160) : QColor(0x55, 0x55, 0x55));
        QRectF bottom(r.left(), top.bottom() + 1, r.width(), r.bottom() - top.bottom() - 2);
        p->drawText(bottom, Qt::AlignHCenter | Qt::AlignTop,
                    QFontMetricsF(s).elidedText(subtitle_, Qt::ElideRight, r.width()));
    }

    void drawLeafText(QPainter* p, const QRectF& r) {
        QFont f = p->font();
        f.setPixelSize(12);
        f.setBold(wrapSub_);
        QFont s = f;
        s.setBold(false);
        s.setPixelSize(10);
        if (wrapSub_ && !subtitle_.isEmpty()) {
            // A whole DAG: the name on top, then the description and summary, wrapped.
            QFontMetricsF fm(f), sm(s);
            QRectF top(r.left(), r.top(), r.width(), fm.height() * 2);
            QRectF needTop = fm.boundingRect(top, Qt::AlignHCenter | Qt::TextWordWrap, label_);
            p->setFont(f);
            p->setPen(text_.isValid() ? text_ : QColor(0x1F, 0x1F, 0x1F));
            p->drawText(QRectF(r.left(), r.top(), r.width(), needTop.height()), Qt::AlignHCenter | Qt::TextWordWrap, label_);
            QRectF rest(r.left(), r.top() + needTop.height() + 2, r.width(), r.height() - needTop.height() - 2);
            p->setFont(s);
            p->setPen(text_.isValid() ? text_.lighter(text_.lightness() > 120 ? 100 : 160) : QColor(0x55, 0x55, 0x55));
            p->drawText(rest, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, subtitle_);
            return;
        }
        const double subH = subtitle_.isEmpty() ? 0 : QFontMetricsF(s).height() + 1;
        QRectF labelRect(r.left(), r.top(), r.width(), r.height() - subH);
        QFontMetricsF fm(f);
        QRectF need = fm.boundingRect(labelRect, Qt::AlignCenter | Qt::TextWordWrap, label_);
        p->setFont(f);
        p->setPen(text_.isValid() ? text_ : QColor(0x1F, 0x1F, 0x1F));
        if (need.height() > labelRect.height() + 1) {
            p->drawText(labelRect, Qt::AlignCenter, fm.elidedText(label_, Qt::ElideMiddle, labelRect.width()));
        } else {
            p->drawText(labelRect, Qt::AlignCenter | Qt::TextWordWrap, label_);
        }
        if (!subtitle_.isEmpty()) {
            p->setFont(s);
            p->setPen(text_.isValid() ? text_.lighter(text_.lightness() > 120 ? 100 : 160) : QColor(0x55, 0x55, 0x55));
            QRectF sub(r.left(), r.bottom() - subH, r.width(), subH);
            p->drawText(sub, Qt::AlignHCenter | Qt::AlignTop,
                        QFontMetricsF(s).elidedText(subtitle_, Qt::ElideRight, r.width()));
        }
    }

    QRectF rect_;
    double header_;
    QString id_, label_, subtitle_;
    bool container_;
    bool wrapSub_ = false;
    QColor fill_, stroke_, body_;
    QColor text_;  // set: replaces the text colors
    bool strong_ = false;
    d2d::Shape shape_ = d2d::Shape::Rounded;
    bool dashed_ = false;
    bool match_ = false;
};

// ---------------------------------------------------------------------------
// Edge
// ---------------------------------------------------------------------------
class EdgeItem : public QGraphicsPathItem {
public:
    EdgeItem(const d2d::Edge& e, const QPainterPath& path)
        : from_(qs(e.from)), to_(qs(e.to)) {
        d2d::EdgeLook look = d2d::edgeLook(e.kind);
        color_ = QColor(look.color);
        width_ = look.width;
        dashed_ = look.dashed;
        setPath(path);
        setZValue(500);
        applyPen(false);
        QString tip;
        if (!e.label.empty()) tip = qs(e.label);
        if (!e.tooltip.empty()) tip += (tip.isEmpty() ? "" : "\n") + qs(e.tooltip);
        if (!tip.isEmpty()) setToolTip(tip);
    }

    const QString& from() const { return from_; }
    const QString& to() const { return to_; }

    void setActive(bool active) {
        applyPen(active);
        update();
    }

    QRectF boundingRect() const override { return QGraphicsPathItem::boundingRect().adjusted(-10, -10, 10, 10); }

    QPainterPath shape() const override {
        QPainterPathStroker st;
        st.setWidth(8);
        return st.createStroke(path());
    }

    void paint(QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w) override {
        p->setRenderHint(QPainter::Antialiasing);
        QGraphicsPathItem::paint(p, o, w);
        const QPainterPath& pa = path();
        if (pa.isEmpty()) return;
        QPointF tip = pa.pointAtPercent(1.0);
        double angle = qDegreesToRadians(pa.angleAtPercent(0.999));
        const double size = 7 + pen().widthF() * 1.5;
        QPointF a = tip - QPointF(std::cos(angle) * size - std::sin(angle) * size * 0.5,
                                  -std::sin(angle) * size - std::cos(angle) * size * 0.5);
        QPointF b = tip - QPointF(std::cos(angle) * size + std::sin(angle) * size * 0.5,
                                  -std::sin(angle) * size + std::cos(angle) * size * 0.5);
        QPolygonF head;
        head << tip << a << b;
        p->setPen(Qt::NoPen);
        p->setBrush(pen().color());
        p->drawPolygon(head);
    }

private:
public:
    void setBaseColor(const QColor& c, double width) {
        color_ = c;
        width_ = width;
        applyPen(false);
    }

private:
    void applyPen(bool active) {
        QPen pen(color_, active ? width_ * 2.2 : width_);
        if (dashed_) pen.setStyle(Qt::DashLine);
        pen.setCapStyle(Qt::RoundCap);
        setPen(pen);
    }

    QString from_, to_;
    QColor color_;
    double width_ = 1;
    bool dashed_ = false;
};

// ---------------------------------------------------------------------------
// View
// ---------------------------------------------------------------------------
DiagramView::DiagramView(QWidget* parent) : QGraphicsView(parent) {
    setScene(new QGraphicsScene(this));
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    setDragMode(QGraphicsView::ScrollHandDrag);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setViewportUpdateMode(QGraphicsView::SmartViewportUpdate);
    setFrameShape(QFrame::NoFrame);
    connect(scene(), &QGraphicsScene::selectionChanged, this, [this]() {
        QString id;
        const auto items = scene()->selectedItems();
        if (!items.isEmpty()) {
            if (auto* n = dynamic_cast<NodeItem*>(items.first())) id = n->id();
        }
        applyHighlight(id);
        if (onSelectionChanged) onSelectionChanged(id);
    });
}

void DiagramView::clearGraph() {
    scene()->clearSelection();
    scene()->clear();
    nodes_.clear();
    edges_.clear();
    matches_.clear();
    matchIndex_ = -1;
    lastSearch_.clear();
    graph_ = d2d::Graph();
    resetTransform();
}

void DiagramView::showGraph(const d2d::Graph& graph, bool leftToRight) {
    clearGraph();
    graph_ = graph;
    d2d::LayoutOptions lo;
    lo.leftToRight = leftToRight;
    auto boxes = d2d::layoutGraph(graph_, lo);

    // Boxes are relative to the parent container: compute scene positions.
    std::unordered_map<std::string, QPointF> absPos;
    std::function<QPointF(const std::string&, int)> posOf = [&](const std::string& id, int guard) -> QPointF {
        auto it = absPos.find(id);
        if (it != absPos.end()) return it->second;
        const d2d::Node* n = graph_.find(id);
        const d2d::Box& b = boxes[id];
        QPointF p(b.x, b.y);
        if (n && !n->parent.empty() && graph_.has(n->parent) && guard < 64) p += posOf(n->parent, guard + 1);
        absPos[id] = p;
        return p;
    };
    auto depthOf = [&](const d2d::Node& n) {
        int d = 0;
        const d2d::Node* cur = &n;
        while (cur && !cur->parent.empty() && d < 64) {
            cur = graph_.find(cur->parent);
            ++d;
        }
        return d;
    };

    for (const auto& n : graph_.nodes()) {
        const d2d::Box& b = boxes[n.id];
        QPointF p = posOf(n.id, 0);
        double header = d2d::isContainer(n.kind) ? d2d::containerHeader(n, lo) : 0;
        const NodeColors* nc = nullptr;
        if (!colors_.isEmpty()) {
            auto it = colors_.constFind(qs(n.id));
            nc = it != colors_.constEnd() ? &it.value() : &others_;
        }
        auto* item = new NodeItem(n, QRectF(0, 0, b.w, b.h), header, depthOf(n), nc);
        item->setPos(p);
        scene()->addItem(item);
        nodes_.insert(qs(n.id), item);
    }

    for (const auto& e : graph_.edges()) {
        NodeItem* a = nodes_.value(qs(e.from));
        NodeItem* b = nodes_.value(qs(e.to));
        if (!a || !b) continue;
        QRectF ra = a->sceneBox(), rb = b->sceneBox();
        QPainterPath path;
        if (leftToRight) {
            bool forward = rb.left() >= ra.right() - 1;
            QPointF s = forward ? QPointF(ra.right(), ra.center().y()) : QPointF(ra.center().x(), ra.bottom());
            QPointF t = forward ? QPointF(rb.left(), rb.center().y()) : QPointF(rb.center().x(), rb.bottom());
            path.moveTo(s);
            if (forward) {
                double dx = std::max(30.0, (t.x() - s.x()) * 0.5);
                path.cubicTo(s + QPointF(dx, 0), t - QPointF(dx, 0), t);
            } else {
                double dy = 40 + std::abs(t.x() - s.x()) * 0.08;
                double low = std::max(s.y(), t.y()) + dy;
                path.cubicTo(QPointF(s.x(), low), QPointF(t.x(), low), t);
            }
        } else {
            bool forward = rb.top() >= ra.bottom() - 1;
            QPointF s = forward ? QPointF(ra.center().x(), ra.bottom()) : QPointF(ra.right(), ra.center().y());
            QPointF t = forward ? QPointF(rb.center().x(), rb.top()) : QPointF(rb.right(), rb.center().y());
            path.moveTo(s);
            if (forward) {
                double dy = std::max(25.0, (t.y() - s.y()) * 0.5);
                path.cubicTo(s + QPointF(0, dy), t - QPointF(0, dy), t);
            } else {
                double right = std::max(s.x(), t.x()) + 40 + std::abs(t.y() - s.y()) * 0.08;
                path.cubicTo(QPointF(right, s.y()), QPointF(right, t.y()), t);
            }
        }
        auto* item = new EdgeItem(e, path);
        if (!colors_.isEmpty()) {
            auto ca = colors_.constFind(qs(e.from)), cb = colors_.constFind(qs(e.to));
            if (ca != colors_.constEnd() && cb != colors_.constEnd()) item->setBaseColor(cb->stroke, 1.8);
            else item->setBaseColor(QColor(0xD0, 0xD0, 0xD0), 1.0);
        }
        scene()->addItem(item);
        edges_.push_back(item);
    }
    QRectF all = scene()->itemsBoundingRect().adjusted(-60, -60, 60, 60);
    scene()->setSceneRect(all);
    zoomToReadable();
    autoFit_ = true;
}

void DiagramView::applyHighlight(const QString& selected) {
    if (selected.isEmpty()) {
        for (auto* n : nodes_) n->setOpacity(1.0);
        for (auto* e : edges_) {
            e->setOpacity(1.0);
            e->setActive(false);
        }
        return;
    }
    // The selected node, its descendants (for containers), and the nodes linked to them.
    QSet<QString> focus{selected};
    for (const auto& n : graph_.nodes()) {
        const d2d::Node* cur = &n;
        int guard = 0;
        while (cur && !cur->parent.empty() && guard++ < 64) {
            if (qs(cur->parent) == selected) {
                focus.insert(qs(n.id));
                break;
            }
            cur = graph_.find(cur->parent);
        }
    }
    QSet<QString> active = focus;
    for (auto* e : edges_) {
        bool on = focus.contains(e->from()) || focus.contains(e->to());
        e->setActive(on);
        e->setOpacity(on ? 1.0 : 0.3);
        if (on) {
            active.insert(e->from());
            active.insert(e->to());
        }
    }
    // Containers of active nodes stay visible.
    QSet<QString> containers;
    for (const auto& id : active) {
        const d2d::Node* n = graph_.find(id.toStdString());
        int guard = 0;
        while (n && !n->parent.empty() && guard++ < 64) {
            containers.insert(qs(n->parent));
            n = graph_.find(n->parent);
        }
    }
    for (auto it = nodes_.begin(); it != nodes_.end(); ++it) {
        NodeItem* n = it.value();
        if (active.contains(it.key())) n->setOpacity(1.0);
        else if (containers.contains(it.key())) n->setOpacity(0.9);
        else n->setOpacity(n->isContainer() ? 0.6 : 0.4);
    }
}

int DiagramView::search(const QString& text, bool next) {
    const QString t = text.trimmed();
    if (t != lastSearch_ || !next) {
        for (auto* m : matches_) m->setMatch(false);
        matches_.clear();
        matchIndex_ = -1;
        lastSearch_ = t;
        if (!t.isEmpty()) {
            for (auto* n : nodes_) {
                if (n->label().contains(t, Qt::CaseInsensitive) || n->id().contains(t, Qt::CaseInsensitive)) {
                    matches_.push_back(n);
                }
            }
            std::sort(matches_.begin(), matches_.end(), [](NodeItem* a, NodeItem* b) {
                QRectF ra = a->sceneBox(), rb = b->sceneBox();
                return ra.top() != rb.top() ? ra.top() < rb.top() : ra.left() < rb.left();
            });
            for (auto* m : matches_) m->setMatch(true);
        }
    }
    if (matches_.isEmpty()) return 0;
    matchIndex_ = (matchIndex_ + 1) % static_cast<int>(matches_.size());
    NodeItem* cur = matches_.at(matchIndex_);
    centerOn(cur);
    return static_cast<int>(matches_.size());
}

bool DiagramView::selectNode(const QString& id) {
    NodeItem* n = nodes_.value(id);
    if (!n) return false;
    scene()->clearSelection();
    n->setSelected(true);
    autoFit_ = false;
    if (transform().m11() < 0.75) scaleBy(0.75 / transform().m11());
    centerOn(n);
    return true;
}

void DiagramView::scaleBy(double factor) {
    autoFit_ = false;
    double current = transform().m11();
    double target = std::clamp(current * factor, 0.05, 4.0);
    scale(target / current, target / current);
}

void DiagramView::zoomIn() { scaleBy(1.25); }
void DiagramView::zoomOut() { scaleBy(1 / 1.25); }

void DiagramView::zoomReset() {
    autoFit_ = false;
    resetTransform();
}

void DiagramView::zoomToFit() {
    autoFit_ = false;
    fitAll();
}

void DiagramView::fitAll() {
    if (nodes_.isEmpty()) return;
    QRectF r = scene()->itemsBoundingRect().adjusted(-30, -30, 30, 30);
    fitInView(r, Qt::KeepAspectRatio);
    // Small diagrams are not blown up.
    if (transform().m11() > 1.2) {
        resetTransform();
        scale(1.2, 1.2);
        centerOn(r.center());
    }
}

void DiagramView::zoomToReadable() {
    if (nodes_.isEmpty()) return;
    const double minReadable = 0.65;
    QRectF r = scene()->itemsBoundingRect().adjusted(-30, -30, 30, 30);
    fitAll();
    if (transform().m11() >= minReadable) return;
    resetTransform();
    scale(minReadable, minReadable);
    const QSizeF vis(viewport()->width() / minReadable, viewport()->height() / minReadable);
    centerOn(r.left() + vis.width() / 2, r.top() + std::min(vis.height(), r.height()) / 2);
}

void DiagramView::resizeEvent(QResizeEvent* event) {
    QGraphicsView::resizeEvent(event);
    if (autoFit_) zoomToReadable();
}

void DiagramView::mousePressEvent(QMouseEvent* event) {
    autoFit_ = false;
    QGraphicsView::mousePressEvent(event);
}

void DiagramView::wheelEvent(QWheelEvent* event) {
    autoFit_ = false;
    if (event->modifiers() & Qt::ShiftModifier) {
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - event->angleDelta().y());
        event->accept();
        return;
    }
    double steps = event->angleDelta().y() / 120.0;
    if (steps == 0) return;
    scaleBy(std::pow(1.15, steps));
    event->accept();
}

void DiagramView::drawBackground(QPainter* painter, const QRectF& rect) {
    painter->fillRect(rect, QColor(0xFA, 0xFB, 0xFC));
    if (transform().m11() < 0.45) return;
    const int step = 20;
    QPen pen(QColor(0xE8, 0xEA, 0xED));
    pen.setWidth(0);
    painter->setPen(pen);
    double left = std::floor(rect.left() / step) * step;
    double top = std::floor(rect.top() / step) * step;
    QVector<QLineF> lines;
    for (double x = left; x < rect.right(); x += step) lines.append(QLineF(x, rect.top(), x, rect.bottom()));
    for (double y = top; y < rect.bottom(); y += step) lines.append(QLineF(rect.left(), y, rect.right(), y));
    painter->drawLines(lines);
}

QImage DiagramView::toImage(int maxSide) {
    if (nodes_.isEmpty()) return QImage();
    const auto selected = scene()->selectedItems();
    QString selectedId;
    if (!selected.isEmpty()) {
        if (auto* n = dynamic_cast<NodeItem*>(selected.first())) selectedId = n->id();
    }
    applyHighlight(QString());
    for (auto* m : matches_) m->setMatch(false);
    QSignalBlocker block(scene());
    scene()->clearSelection();

    QRectF r = scene()->itemsBoundingRect().adjusted(-20, -20, 20, 20);
    double s = std::min(2.0, maxSide / std::max(r.width(), r.height()));
    QImage img(QSize(std::max(1, int(r.width() * s)), std::max(1, int(r.height() * s))), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    {
        QPainter p(&img);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        scene()->render(&p, QRectF(0, 0, img.width(), img.height()), r);
    }
    for (auto* m : matches_) m->setMatch(true);
    if (!selectedId.isEmpty() && nodes_.contains(selectedId)) {
        nodes_[selectedId]->setSelected(true);
        applyHighlight(selectedId);
    }
    return img;
}

QString DiagramView::describe(const QString& id) const {
    const d2d::Node* n = graph_.find(id.toStdString());
    if (!n) return QString();
    QString kind;
    switch (n->kind) {
        case d2d::NodeKind::Task: kind = L("Task"); break;
        case d2d::NodeKind::Dag: kind = L("DAG / flow"); break;
        case d2d::NodeKind::Group: kind = L("Task group"); break;
        case d2d::NodeKind::Schema: kind = n->subtitle == "file" ? L("SQL file") : L("Schema"); break;
        case d2d::NodeKind::Table: kind = L("Table"); break;
        case d2d::NodeKind::View: kind = L("View"); break;
        case d2d::NodeKind::External:
            kind = n->variant == "kafka" ? L("Kafka topic")
                   : n->variant == "s3" ? L("Object storage")
                   : n->variant == "system" ? L("External system")
                                            : L("External object");
            break;
        case d2d::NodeKind::Dataset: kind = L("Dataset"); break;
        case d2d::NodeKind::Query: kind = L("SELECT query"); break;
        case d2d::NodeKind::Pipeline: kind = L("DAG (whole)"); break;
    }
    QString out = "<b>" + qs(n->label).toHtmlEscaped() + "</b> &nbsp;<span style='color:#666'>" + kind + "</span>";
    if (!n->subtitle.empty() && n->kind != d2d::NodeKind::Schema) {
        out += "<br>" + qs(n->subtitle).toHtmlEscaped().replace("\n", "<br>");
    }
    if (!n->variant.empty() && n->kind == d2d::NodeKind::Table) {
        QString role = n->variant == "source" ? L("source (only read)")
                       : n->variant == "final" ? L("final (only written)")
                       : n->variant == "intermediate" ? L("intermediate")
                                                      : qs(n->variant);
        out += "<br>" + L("Role") + ": " + role;
    }
    if (!n->files.empty()) {
        QStringList files;
        for (size_t i = 0; i < n->files.size() && i < 8; ++i) files << qs(n->files[i]).toHtmlEscaped();
        if (n->files.size() > 8) files << QString("... +%1").arg(n->files.size() - 8);
        out += "<br>" + L("Defined in") + ": " + files.join(", ");
    }
    QStringList ins, outs;
    for (const auto& e : graph_.edges()) {
        if (e.to == n->id) {
            const d2d::Node* o = graph_.find(e.from);
            if (o) ins << qs(o->label).toHtmlEscaped();
        }
        if (e.from == n->id) {
            const d2d::Node* o = graph_.find(e.to);
            if (o) outs << qs(o->label).toHtmlEscaped();
        }
    }
    auto list = [](QStringList l) {
        l.removeDuplicates();
        if (l.size() > 12) {
            int more = l.size() - 12;
            l = l.mid(0, 12);
            l << QString("... +%1").arg(more);
        }
        return l.join(", ");
    };
    if (!ins.isEmpty()) out += "<br>" + L("Upstream") + " (" + QString::number(ins.size()) + "): " + list(ins);
    if (!outs.isEmpty()) out += "<br>" + L("Downstream") + " (" + QString::number(outs.size()) + "): " + list(outs);
    if (!n->tooltip.empty() && n->tooltip != n->label) {
        QString t = qs(n->tooltip);
        if (t.size() > 1500) t = t.left(1500) + "...";
        out += "<pre style='margin-top:6px;color:#333'>" + t.toHtmlEscaped() + "</pre>";
    }
    return out;
}

}  // namespace gui
