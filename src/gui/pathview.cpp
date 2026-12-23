// SPDX-License-Identifier: MIT
#include "pathview.hpp"

#include <QFontMetricsF>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyleOptionGraphicsItem>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include "report.hpp"
#include "theme.hpp"

namespace gui {

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }

struct Pal {
    QColor card, text, muted, edge, red, redBg, org, orgBg, yel, yelBg, grn, grnBg, blue, blueBg, file, canvas, dot;
};

const Pal& pal() {
    static const Pal light{QColor("#ffffff"), QColor("#1f2328"), QColor("#656d76"), QColor("#afb8c1"), QColor("#cf222e"),
                           QColor("#ffebe9"), QColor("#bc4c00"), QColor("#fff1e5"), QColor("#9a6700"), QColor("#fff8c5"),
                           QColor("#1a7f37"), QColor("#dafbe1"), QColor("#0969da"), QColor("#ddf4ff"), QColor("#f6f8fa"),
                           QColor("#f6f8fa"), QColor("#d8dee4")};
    static const Pal dark{QColor("#161b22"), QColor("#e6edf3"), QColor("#8d96a0"), QColor("#484f58"), QColor("#ff7b72"),
                          QColor("#3c1618"), QColor("#ffa657"), QColor("#3d1d00"), QColor("#e3b341"), QColor("#3b2a00"),
                          QColor("#56d364"), QColor("#0f3d1e"), QColor("#4493f8"), QColor("#0c2d6b"), QColor("#21262d"),
                          QColor("#0d1117"), QColor("#21262d")};
    return themeIsDark() ? dark : light;
}

QColor toneColor(int tone) {
    const Pal& p = pal();
    switch (tone) {
        case 1: return p.grn;
        case 2: return p.yel;
        case 3: return p.red;
        case 4: return p.muted;
        default: return p.text;
    }
}

QColor levelLine(imp::Level l) {
    const Pal& p = pal();
    return l == imp::Level::Breaking ? p.org : l == imp::Level::Warning ? p.yel : p.edge;
}

}  // namespace

// ---------------------------------------------------------------------------
// Card
// ---------------------------------------------------------------------------
class PathCard : public QGraphicsItem {
public:
    PathCard(const imp::PathNode& n, int index, const std::string& lang) : n_(n), index_(index), ru_(lang == "ru") {
        rect_ = QRectF(n.x, n.y, n.w, n.h);
        setFlag(ItemIsSelectable);
        setAcceptHoverEvents(true);
        setCursor(Qt::PointingHandCursor);
        setZValue(10);
        const bool ru = lang == "ru";
        if (n.state == "fails") pill_ = ru ? QString::fromUtf8("УПАДЁТ") : QString("FAILS"), pillTone_ = 3;
        else if (n.state == "changed") pill_ = qs(imp::levelText(n.level, lang)).toUpper(), pillTone_ = n.level == imp::Level::Breaking ? 3 : n.level == imp::Level::Warning ? 2 : 1;
        else if (n.state == "reached" && n.final) pill_ = ru ? QString::fromUtf8("ВИТРИНА") : QString("MART"), pillTone_ = n.level == imp::Level::Breaking ? 5 : 6;
        else if (n.state == "reached") pill_ = (ru ? QString::fromUtf8("шаг ") : QString("hop ")) + QString::number(n.hop), pillTone_ = n.level == imp::Level::Breaking ? 5 : 2;
        QString tip = "<b>" + qs(n.title).toHtmlEscaped() + "</b>";
        if (!n.sub.empty()) tip += "<br>" + qs(n.sub).toHtmlEscaped();
        for (const auto& l : n.lines) tip += "<br>" + qs(l.text).toHtmlEscaped();
        if (!n.owners.empty()) {
            QStringList o;
            for (const auto& x : n.owners) o << qs(x).toHtmlEscaped();
            tip += "<br><br>" + o.join(" ");
        }
        setToolTip(tip);
    }

    int index() const { return index_; }
    const imp::PathNode& node() const { return n_; }
    void setDim(bool d) {
        if (dim_ == d) return;
        dim_ = d;
        setOpacity(d ? 0.16 : 1.0);
    }

    QRectF boundingRect() const override { return rect_.adjusted(-4, -4, 4, 4); }

    void paint(QPainter* p, const QStyleOptionGraphicsItem*, QWidget*) override {
        const Pal& c = pal();
        QColor fill = c.card, stroke = c.edge, bar = c.edge;
        const std::string& s = n_.state;
        const imp::Level l = n_.level;
        if (s == "mr") fill = c.blueBg, stroke = c.blue, bar = c.blue;
        else if (s == "file") fill = c.file, stroke = c.edge, bar = c.muted;
        else if (s == "fails" || (s == "changed" && l == imp::Level::Breaking)) fill = c.redBg, stroke = c.red, bar = c.red;
        else if (s == "changed" && l == imp::Level::Warning) fill = c.yelBg, stroke = c.yel, bar = c.yel;
        else if (s == "changed") fill = c.grnBg, stroke = c.grn, bar = c.grn;
        else if (l == imp::Level::Breaking) fill = c.orgBg, stroke = c.org, bar = c.org;
        else if (l == imp::Level::Warning) bar = c.yel;

        p->setRenderHint(QPainter::Antialiasing);
        QPen pen(stroke, n_.final ? 2.6 : s == "fails" ? 2.4 : 1.2);
        if (s == "fails") pen.setDashPattern({5, 3});
        if (hover_ && !isSelected()) pen.setWidthF(pen.widthF() + 0.8);
        p->setPen(pen);
        p->setBrush(fill);
        p->drawRoundedRect(rect_, 8, 8);
        if (isSelected()) {
            QPen sel(themeAccent(), 3);
            p->setPen(sel);
            p->setBrush(Qt::NoBrush);
            p->drawRoundedRect(rect_.adjusted(-3, -3, 3, 3), 10, 10);
        }
        p->setPen(Qt::NoPen);
        p->setBrush(bar);
        p->drawRoundedRect(QRectF(rect_.x() + 1.5, rect_.y() + 6, 4, rect_.height() - 12), 2, 2);

        QFont base = p->font();
        // Pill on the right: the state of the node.
        double pillW = 0;
        if (!pill_.isEmpty()) {
            QFont f = base;
            f.setPointSizeF(6.8);
            f.setBold(true);
            QFontMetricsF fm(f);
            pillW = fm.horizontalAdvance(pill_) + 12;
            QRectF pr(rect_.right() - pillW - 8, rect_.y() + 8, pillW, 15);
            QColor pc = pillTone_ == 3 ? c.red : pillTone_ == 2 ? c.yel : pillTone_ == 1 ? c.grn : pillTone_ == 5 ? c.org : c.blue;
            p->setBrush(pc);
            p->drawRoundedRect(pr, 7.5, 7.5);
            p->setFont(f);
            p->setPen(c.card);
            p->drawText(pr, Qt::AlignCenter, pill_);
        }
        const double left = rect_.x() + 14, width = rect_.width() - 24;
        QFont tf = base;
        tf.setPointSizeF(9.4);
        tf.setBold(true);
        p->setFont(tf);
        p->setPen(c.text);
        QFontMetricsF tm(tf);
        p->drawText(QPointF(left, rect_.y() + 21), tm.elidedText(qs(n_.title), Qt::ElideMiddle, width - pillW - 6));
        QFont sf = base;
        sf.setPointSizeF(7.8);
        p->setFont(sf);
        p->setPen(c.muted);
        QFontMetricsF sm(sf);
        p->drawText(QPointF(left, rect_.y() + 37), sm.elidedText(qs(n_.sub), Qt::ElideRight, width));

        QFont lf = base;
        lf.setPointSizeF(8.2);
        p->setFont(lf);
        QFontMetricsF lm(lf);
        const double lines = rect_.height() > imp::kPathHeader ? std::round((rect_.height() - imp::kPathHeader - 8) / imp::kPathLine) : 0;
        const size_t maxLines = static_cast<size_t>(std::max(0.0, lines));
        const bool more = n_.lines.size() > maxLines;
        const size_t shown = more && maxLines ? maxLines - 1 : std::min(maxLines, n_.lines.size());
        double y = rect_.y() + imp::kPathHeader + 12;
        for (size_t k = 0; k < shown; ++k, y += imp::kPathLine) {
            p->setPen(toneColor(n_.lines[k].tone));
            p->drawText(QPointF(left, y), lm.elidedText(qs(n_.lines[k].text), Qt::ElideRight, width));
        }
        if (more && maxLines) {
            p->setPen(c.muted);
            QString t = (ru_ ? QString::fromUtf8("+ ещё %1") : QString("+ %1 more")).arg(n_.lines.size() - shown);
            p->drawText(QPointF(left, y), t);
        }
        p->setFont(base);
    }

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent*) override {
        hover_ = true;
        update();
    }
    void hoverLeaveEvent(QGraphicsSceneHoverEvent*) override {
        hover_ = false;
        update();
    }

private:
    imp::PathNode n_;
    int index_;
    QRectF rect_;
    QString pill_;
    int pillTone_ = 0;
    bool ru_ = false;
    bool dim_ = false;
    bool hover_ = false;
};

// ---------------------------------------------------------------------------
// Link
// ---------------------------------------------------------------------------
class PathLink : public QGraphicsItem {
public:
    PathLink(const imp::PathEdge& e, const imp::PathNode& a, const imp::PathNode& b) : e_(e) {
        double x1 = a.x + a.w, y1 = a.y + a.h / 2, x2 = b.x - 7, y2 = b.y + b.h / 2;
        double dx = std::max(40.0, (x2 - x1) / 2);
        if (x2 <= x1) {
            x1 = a.x + a.w / 2;
            y1 = a.y + a.h;
            dx = 60;
        }
        path_.moveTo(x1, y1);
        path_.cubicTo(x1 + dx, y1, x2 - dx, y2, x2, y2);
        tip_ = QPointF(x2, y2);
        mid_ = path_.pointAtPercent(0.5);
        setZValue(e.kind == "broken" ? 2 : 1);
        setAcceptedMouseButtons(Qt::NoButton);
    }
    void setDim(bool d) {
        if (dim_ == d) return;
        dim_ = d;
        setOpacity(d ? 0.12 : 1.0);
    }
    void setStrong(bool s) {
        if (strong_ == s) return;
        strong_ = s;
        update();
    }
    QRectF boundingRect() const override { return path_.boundingRect().adjusted(-12, -12, 12, 12); }
    void paint(QPainter* p, const QStyleOptionGraphicsItem*, QWidget*) override {
        const Pal& c = pal();
        const bool broken = e_.kind == "broken";
        QColor col = broken ? c.red : e_.kind == "change" ? c.muted : levelLine(e_.level);
        p->setRenderHint(QPainter::Antialiasing);
        QPen pen(col, (broken ? 2.2 : 1.6) + (strong_ ? 0.9 : 0));
        if (broken) pen.setDashPattern({4, 3});
        p->setPen(pen);
        p->setBrush(Qt::NoBrush);
        p->drawPath(path_);
        QPolygonF head;
        head << QPointF(tip_.x() + 7, tip_.y()) << QPointF(tip_.x(), tip_.y() - 4.5) << QPointF(tip_.x(), tip_.y() + 4.5);
        p->setPen(Qt::NoPen);
        p->setBrush(col);
        p->drawPolygon(head);
        if (broken) {
            p->drawEllipse(mid_, 8, 8);
            QFont f = p->font();
            f.setPointSizeF(7.5);
            f.setBold(true);
            p->setFont(f);
            p->setPen(Qt::white);
            p->drawText(QRectF(mid_.x() - 8, mid_.y() - 8, 16, 16), Qt::AlignCenter, QString::fromUtf8("×"));
        }
    }

private:
    imp::PathEdge e_;
    QPainterPath path_;
    QPointF tip_, mid_;
    bool dim_ = false;
    bool strong_ = false;
};

// ---------------------------------------------------------------------------
// View
// ---------------------------------------------------------------------------
PathView::PathView(QWidget* parent) : QGraphicsView(parent) {
    setScene(new QGraphicsScene(this));
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    setDragMode(QGraphicsView::ScrollHandDrag);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setFrameShape(QFrame::NoFrame);
    connect(scene(), &QGraphicsScene::selectionChanged, this, [this]() {
        if (syncing_) return;
        int i = -1;
        const auto items = scene()->selectedItems();
        if (!items.isEmpty()) {
            if (auto* c = dynamic_cast<PathCard*>(items.first())) i = c->index();
        }
        selected_ = i;
        applyHighlight();
        if (onSelectionChanged) onSelectionChanged(i);
    });
}

// The scene is deleted after the view: its last selection change must not reach the cards.
PathView::~PathView() {
    syncing_ = true;
    onSelectionChanged = nullptr;
    scene()->disconnect(this);
    cards_.clear();
    links_.clear();
}

void PathView::clearGraph() {
    syncing_ = true;
    scene()->clear();
    syncing_ = false;
    cards_.clear();
    links_.clear();
    graph_ = imp::PathGraph();
    selected_ = -1;
    searchIndex_ = -1;
}

void PathView::setGraph(const imp::PathGraph& graph, const std::string& lang) {
    std::string keep = selected_ >= 0 && static_cast<size_t>(selected_) < graph_.nodes.size() ? graph_.nodes[selected_].id : "";
    clearGraph();
    graph_ = graph;
    lang_ = lang;
    for (const auto& e : graph_.edges) {
        auto* l = new PathLink(e, graph_.nodes[static_cast<size_t>(e.from)], graph_.nodes[static_cast<size_t>(e.to)]);
        scene()->addItem(l);
        links_.push_back(l);
    }
    for (size_t i = 0; i < graph_.nodes.size(); ++i) {
        auto* c = new PathCard(graph_.nodes[i], static_cast<int>(i), lang);
        scene()->addItem(c);
        cards_.push_back(c);
    }
    scene()->setSceneRect(QRectF(-40, -40, graph_.width + 80, graph_.height + 80));
    autoFit_ = true;
    zoomToReadable();
    if (!keep.empty()) selectId(keep, false);
}

void PathView::selectNode(int index, bool scroll) {
    syncing_ = true;
    scene()->clearSelection();
    if (index >= 0 && static_cast<size_t>(index) < cards_.size()) cards_[static_cast<size_t>(index)]->setSelected(true);
    else index = -1;
    syncing_ = false;
    selected_ = index;
    applyHighlight();
    if (index >= 0 && scroll) {
        autoFit_ = false;
        ensureVisible(cards_[static_cast<size_t>(index)], 80, 60);
    }
    if (onSelectionChanged) onSelectionChanged(index);
}

bool PathView::selectId(const std::string& id, bool scroll) {
    int i = graph_.index(id);
    if (i < 0) return false;
    selectNode(i, scroll);
    return true;
}

void PathView::applyHighlight() {
    if (selected_ < 0) {
        for (auto* c : cards_) c->setDim(false);
        for (auto* l : links_) {
            l->setDim(false);
            l->setStrong(false);
        }
        return;
    }
    std::vector<char> nodes, edges;
    imp::pathThrough(graph_, selected_, nodes, edges);
    for (size_t i = 0; i < cards_.size(); ++i) cards_[i]->setDim(!nodes[i]);
    for (size_t i = 0; i < links_.size(); ++i) {
        links_[i]->setDim(!edges[i]);
        links_[i]->setStrong(edges[i]);
    }
}

int PathView::search(const QString& text) {
    QString t = text.trimmed();
    if (t.isEmpty()) {
        lastSearch_.clear();
        return 0;
    }
    std::vector<int> hits;
    for (size_t i = 0; i < graph_.nodes.size(); ++i) {
        if (qs(graph_.nodes[i].title).contains(t, Qt::CaseInsensitive)) hits.push_back(static_cast<int>(i));
    }
    if (hits.empty()) return 0;
    if (t != lastSearch_) searchIndex_ = -1;
    lastSearch_ = t;
    searchIndex_ = (searchIndex_ + 1) % static_cast<int>(hits.size());
    selectNode(hits[static_cast<size_t>(searchIndex_)]);
    return static_cast<int>(hits.size());
}

void PathView::scaleBy(double factor) {
    autoFit_ = false;
    double current = transform().m11();
    double target = std::clamp(current * factor, 0.08, 3.0);
    scale(target / current, target / current);
}

void PathView::zoomIn() { scaleBy(1.25); }
void PathView::zoomOut() { scaleBy(1 / 1.25); }

void PathView::zoomToFit() {
    autoFit_ = false;
    if (cards_.empty()) return;
    QRectF r = scene()->itemsBoundingRect().adjusted(-24, -24, 24, 24);
    fitInView(r, Qt::KeepAspectRatio);
    if (transform().m11() > 1.15) {
        resetTransform();
        scale(1.15, 1.15);
        centerOn(r.center());
    }
}

void PathView::zoomToReadable() {
    if (cards_.empty()) return;
    const bool keep = autoFit_;
    QRectF r = scene()->itemsBoundingRect().adjusted(-24, -24, 24, 24);
    fitInView(r, Qt::KeepAspectRatio);
    if (transform().m11() > 1.15) {
        resetTransform();
        scale(1.15, 1.15);
        centerOn(r.center());
    } else if (transform().m11() < 0.72) {
        resetTransform();
        scale(0.72, 0.72);
        // Start at the MR: the left side, the middle of the height that fits.
        centerOn(r.left() + viewport()->width() / 2.0 / 0.72, r.center().y());
    }
    autoFit_ = keep;
}

QImage PathView::toImage(int maxSide) {
    if (cards_.empty()) return QImage();
    QRectF r = scene()->itemsBoundingRect().adjusted(-20, -20, 20, 20);
    double s = std::min(2.0, maxSide / std::max(r.width(), r.height()));
    QImage img(QSize(std::max(1, int(r.width() * s)), std::max(1, int(r.height() * s))), QImage::Format_ARGB32_Premultiplied);
    img.fill(pal().canvas);
    QPainter p(&img);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    scene()->render(&p, QRectF(), r);
    return img;
}

void PathView::resizeEvent(QResizeEvent* event) {
    QGraphicsView::resizeEvent(event);
    if (autoFit_) zoomToReadable();
}

void PathView::mousePressEvent(QMouseEvent* event) {
    autoFit_ = false;
    QGraphicsView::mousePressEvent(event);
}

void PathView::wheelEvent(QWheelEvent* event) {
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

void PathView::drawBackground(QPainter* painter, const QRectF& rect) {
    const Pal& c = pal();
    painter->fillRect(rect, c.canvas);
    if (transform().m11() < 0.5) return;
    const int step = 24;
    painter->setPen(QPen(c.dot, 1.6, Qt::SolidLine, Qt::RoundCap));
    double left = std::floor(rect.left() / step) * step;
    double top = std::floor(rect.top() / step) * step;
    QVector<QPointF> pts;
    for (double x = left; x < rect.right(); x += step) {
        for (double y = top; y < rect.bottom(); y += step) pts.append(QPointF(x, y));
    }
    painter->drawPoints(pts.data(), static_cast<int>(pts.size()));
}

}  // namespace gui
