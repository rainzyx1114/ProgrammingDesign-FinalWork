#ifndef DS_ITEMS_H
#define DS_ITEMS_H

#include <QGraphicsObject>
#include <QGraphicsPathItem>
#include <QPainterPath>
#include <QString>

#include "layouts.h"

namespace dsitems {
void setLightExport(bool light);
QColor titleColor();
}  // namespace dsitems

// A single value box. QGraphicsObject (not QGraphicsItem) so opacity and pos are
// animatable Q_PROPERTYs, which is what the per-step diff animation drives.
class CellItem : public QGraphicsObject
{
    Q_OBJECT
public:
    explicit CellItem(const dsl::Cell& spec, QGraphicsItem* parent = nullptr);

    QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

    const QString& cellId() const { return m_id; }
    const QString& text() const { return m_text; }
    void updateSpec(const dsl::Cell& spec);
    void setEmphasis(qreal emphasis);
    qreal emphasis() const { return m_emphasis; }

    QRectF sceneRect() const;

private:
    QString m_id;
    QString m_text;
    QString m_caption;
    QString m_role;
    double m_w;
    double m_h;
    bool m_isKey;
    bool m_isRef;
    bool m_roleRight;
    qreal m_emphasis = 0.0;
};

// An arrow between two cells. The path is recomputed from the endpoints' current
// scene rectangles, so it stays attached while cells animate to new positions.
class EdgeItem : public QGraphicsPathItem
{
public:
    EdgeItem(const QString& fromId, const QString& toId, const QString& label,
             const QString& kind);

    void updatePath(const QRectF& from, const QRectF& to);

    QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

    // References between separate objects are routed through this x, clear of
    // every box and heading, instead of straight through the stacked blocks.
    void setLane(double x) { m_lane = x; m_hasLane = x > 0.0; }

    const QString& fromId() const { return m_from; }
    const QString& toId() const { return m_to; }
    const QString& kind() const { return m_kind; }

private:
    QString m_from;
    QString m_to;
    QString m_label;
    QString m_kind;
    // Filled separately: an orthogonal polyline left in the stroked path would
    // be implicitly closed and painted as a solid polygon.
    QPainterPath m_head;
    double m_lane = 0.0;
    bool m_hasLane = false;
};

#endif  // DS_ITEMS_H