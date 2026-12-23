// SPDX-License-Identifier: MIT
// The path of a change as cards in columns: MR, changed files, tables and DAGs, final marts.
// A click on a card keeps only its path: everything upstream up to the MR and everything below it.
#pragma once

#include <QGraphicsView>
#include <QImage>
#include <QString>
#include <functional>
#include <vector>

#include "path.hpp"

namespace gui {

class PathCard;
class PathLink;

class PathView : public QGraphicsView {
public:
    explicit PathView(QWidget* parent = nullptr);
    ~PathView() override;

    // Shows a graph. The graph is copied. Keeps the selected node if it is still there.
    void setGraph(const imp::PathGraph& graph, const std::string& lang);
    void clearGraph();
    bool hasGraph() const { return !cards_.empty(); }
    const imp::PathGraph& graph() const { return graph_; }

    // Selects a node by index (-1: nothing) and scrolls to it.
    void selectNode(int index, bool scroll = true);
    bool selectId(const std::string& id, bool scroll = true);
    int selected() const { return selected_; }

    // Selects the next card whose title contains the text. Returns the number of matches.
    int search(const QString& text);

    void zoomIn();
    void zoomOut();
    void zoomToFit();
    // Fits the page, but not below a readable scale: a large graph starts at its left side.
    void zoomToReadable();

    QImage toImage(int maxSide = 8000);

    // Called with the index of the selected node, or -1.
    std::function<void(int)> onSelectionChanged;

protected:
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void drawBackground(QPainter* painter, const QRectF& rect) override;

private:
    void applyHighlight();
    void scaleBy(double factor);

    imp::PathGraph graph_;
    std::string lang_;
    std::vector<PathCard*> cards_;
    std::vector<PathLink*> links_;
    int selected_ = -1;
    bool autoFit_ = false;
    bool syncing_ = false;
    QString lastSearch_;
    int searchIndex_ = -1;
};

}  // namespace gui
