#ifndef DS_SCENE_BUILDER_H
#define DS_SCENE_BUILDER_H

#include <QGraphicsScene>
#include <QHash>
#include <QObject>
#include <QVariantAnimation>
#include <QVector>

#include "ds_items.h"
#include "scene_projection.h"
#include "trace_model.h"

class QGraphicsSimpleTextItem;

// Chinese display name for a ck::* kind; empty for an unrecognised kind.
QString dsKindLabel(const std::string& kind);

// Turns one TStep into scene items. Objects are stacked vertically, each with a
// title line; cells come from dsl::layoutObject, arrows from TObject::edges and
// from reference-valued elements.
//
// One QVariantAnimation drives every transition: positions, fades and arrow
// re-anchoring all advance on the same tick, so arrows never lag behind cells.
class SceneBuilder : public QObject
{
    Q_OBJECT
public:
    explicit SceneBuilder(QObject* parent = nullptr);

    void rebuild(QGraphicsScene* scene, const TStep& step,
                 const sceneproj::Projection& projection);

    // Incremental update. Only valid for the immediate successor of the last
    // applied step; returns false otherwise so the caller can rebuild.
    bool applyDiff(QGraphicsScene* scene, const TStep& step, bool animate,
                   const sceneproj::Projection& projection);
    void finish();
    void setLightExport(bool light);

    QRectF contentBounds() const { return m_bounds; }

private:
    struct Title {
        QString id;
        QString text;
        QPointF pos;
    };
    struct Link {
        QString from;
        QString to;
        QString label;
        QString kind;
    };
    struct Target {
        QVector<dsl::Cell> cells;
        QVector<Title> titles;
        QVector<Link> links;
        QRectF bounds;
        double laneX = 0.0;
    };
    struct Move {
        CellItem* item = nullptr;
        QPointF from;
        QPointF to;
        qreal opacityFrom = 1.0;
        qreal opacityTo = 1.0;
        qreal emphasisFrom = 0.0;
        qreal emphasisTo = 0.0;
    };
    struct TitleMove {
        QGraphicsSimpleTextItem* item = nullptr;
        QPointF from;
        QPointF to;
        qreal opacityFrom = 1.0;
        qreal opacityTo = 1.0;
    };
    struct Fade {
        QGraphicsItem* item = nullptr;
        qreal opacityFrom = 1.0;
        qreal opacityTo = 1.0;
    };

    Target computeTarget(const TStep& step, const sceneproj::Projection& projection) const;
    void rebuildEdges(const QVector<Link>& links, double laneX, bool animate);
    void updateEdgePaths();
    void syncTitles(const QVector<Title>& titles, bool animate);
    void finishTransition();
    void clear();

    QGraphicsScene* m_scene = nullptr;
    QHash<QString, CellItem*> m_cells;
    QHash<QString, QGraphicsSimpleTextItem*> m_titles;
    QVector<EdgeItem*> m_edges;
    QVector<Move> m_moves;
    QVector<CellItem*> m_dying;
    QVector<TitleMove> m_titleMoves;
    QVector<QGraphicsSimpleTextItem*> m_dyingTitles;
    QVector<Fade> m_edgeFades;
    QVector<EdgeItem*> m_dyingEdges;
    QVariantAnimation m_ticker;
    QRectF m_bounds;
    int m_lastStep = -1;
};

#endif  // DS_SCENE_BUILDER_H