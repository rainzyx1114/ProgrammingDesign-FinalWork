#include "scene_builder.h"

#include <QFont>
#include <QFontMetricsF>
#include <QEasingCurve>
#include <QGraphicsSimpleTextItem>
#include <QSet>
#include <QVariantAnimation>

namespace {

// Tall enough that a vertical reference arrow, which stops just above the target
// cell's caption, still clears this block's heading.
constexpr double kTitleH = 34.0;
constexpr double kObjectGap = 26.0;
constexpr int kTransitionMs = 220;

QString kindLabel(const std::string& kind)
{
    if (kind == ck::Array) return QStringLiteral("数组");
    if (kind == ck::List) return QStringLiteral("列表");
    if (kind == ck::LinkedList) return QStringLiteral("链表");
    if (kind == ck::Stack) return QStringLiteral("栈");
    if (kind == ck::Queue) return QStringLiteral("队列");
    if (kind == ck::Deque) return QStringLiteral("双端队列");
    if (kind == ck::CircularQueue) return QStringLiteral("循环队列");
    if (kind == ck::Tree) return QStringLiteral("树");
    if (kind == ck::Heap) return QStringLiteral("堆");
    if (kind == ck::Graph) return QStringLiteral("图");
    if (kind == ck::HashMap) return QStringLiteral("哈希表");
    if (kind == ck::Map) return QStringLiteral("映射");
    if (kind == ck::Set) return QStringLiteral("集合");
    if (kind == ck::Object) return QStringLiteral("对象");
    return QString();
}

}  // namespace

QString dsKindLabel(const std::string& kind)
{
    return kindLabel(kind);
}

namespace {

QFont titleFont()
{
    QFont font;
    font.setBold(true);
    font.setPointSizeF(9.5);
    return font;
}

// Keeps the first `keep` template arguments of every occurrence of `name`.
void keepTemplateArgs(QString& s, const QString& name, int keep)
{
    int at = 0;
    while ((at = s.indexOf(name + QLatin1Char('<'), at)) >= 0) {
        const int open = at + static_cast<int>(name.size());
        int depth = 0;
        int close = -1;
        int start = open + 1;
        QStringList args;
        for (int i = open; i < s.size(); ++i) {
            const QChar ch = s[i];
            if (ch == QLatin1Char('<')) ++depth;
            else if (ch == QLatin1Char('>')) {
                --depth;
                if (depth == 0) {
                    close = i;
                    args << s.mid(start, i - start);
                    break;
                }
            } else if (ch == QLatin1Char(',') && depth == 1) {
                args << s.mid(start, i - start);
                start = i + 1;
            }
        }
        if (close < 0) break;
        if (args.size() <= keep) {
            at = close;
            continue;
        }
        const QString kept = args.mid(0, keep).join(QStringLiteral(", "));
        s.replace(open + 1, close - open - 1, kept);
        at = open + 1 + static_cast<int>(kept.size());
    }
}

// GDB reports fully-expanded types: std::queue<int, std::deque<int,
// std::allocator<int> > > is unreadable as a heading. Drop allocator arguments
// and, for the container adapters, the underlying container -- both are already
// implied by the kind label next to the name.
QString prettyType(const QString& raw)
{
    QString s = raw;
    int at = 0;
    const QString noise = QStringLiteral("std::allocator");
    while ((at = s.indexOf(noise, at)) >= 0) {
        const int open = s.indexOf(QLatin1Char('<'), at);
        if (open < 0) break;
        int depth = 0;
        int close = open;
        for (; close < s.size(); ++close) {
            if (s[close] == QLatin1Char('<')) ++depth;
            else if (s[close] == QLatin1Char('>')) { --depth; if (depth == 0) break; }
        }
        if (depth != 0) break;
        int from = at;
        while (from > 0 && (s[from - 1] == QLatin1Char(' ') || s[from - 1] == QLatin1Char(',')))
            --from;
        s.remove(from, close - from + 1);
        at = from;
    }

    for (const QString& name : {QStringLiteral("std::__cxx11::basic_string"),
                                QStringLiteral("std::basic_string")}) {
        keepTemplateArgs(s, name, 1);
        s.replace(name + QStringLiteral("<char>"), QStringLiteral("std::string"));
    }
    // Hash, comparison and allocator parameters say nothing about the shape.
    for (const QString& name : {QStringLiteral("std::stack"), QStringLiteral("std::queue"),
                                QStringLiteral("std::priority_queue"), QStringLiteral("std::set"),
                                QStringLiteral("std::multiset"),
                                QStringLiteral("std::unordered_set"),
                                QStringLiteral("std::unordered_multiset")})
        keepTemplateArgs(s, name, 1);
    for (const QString& name : {QStringLiteral("std::map"), QStringLiteral("std::multimap"),
                                QStringLiteral("std::unordered_map"),
                                QStringLiteral("std::unordered_multimap")})
        keepTemplateArgs(s, name, 2);

    s.replace(QStringLiteral(" >"), QStringLiteral(">"));
    s.replace(QStringLiteral(" ,"), QStringLiteral(","));
    return s.simplified();
}

QString objectTitle(const TObject& obj, const infer::Group& group)
{
    QString text = prettyType(QString::fromStdString(obj.typeName));
    const QString label = kindLabel(group.kind);
    if (!label.isEmpty()) text += QStringLiteral("  ·  ") + label;
    if (group.members.size() > 1 && group.kind != ck::Graph && group.kind != ck::HashMap)
        text += QStringLiteral("  ·  %1 节点").arg(static_cast<int>(group.members.size()));
    if (obj.truncated) {
        text += QStringLiteral("  (显示 %1 / 共 %2)")
                    .arg(static_cast<int>(obj.elements.size()))
                    .arg(obj.totalSize);
    }
    if (group.confidence < infer::kConfidenceThreshold)
        text += QStringLiteral("  ·  推断置信度 %1").arg(group.confidence, 0, 'f', 1);
    return text;
}

}  // namespace

SceneBuilder::SceneBuilder(QObject* parent) : QObject(parent)
{
    m_ticker.setDuration(kTransitionMs);
    m_ticker.setEasingCurve(QEasingCurve::OutCubic);
    m_ticker.setStartValue(0.0);
    m_ticker.setEndValue(1.0);
    connect(&m_ticker, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        const qreal t = v.toReal();
        for (const Move& m : m_moves) {
            m.item->setPos(m.from + (m.to - m.from) * t);
            m.item->setOpacity(m.opacityFrom + (m.opacityTo - m.opacityFrom) * t);
            m.item->setEmphasis(m.emphasisFrom + (m.emphasisTo - m.emphasisFrom) * t);
        }
        for (CellItem* item : m_dying) item->setOpacity(1.0 - t);
        for (const TitleMove& m : m_titleMoves) {
            m.item->setPos(m.from + (m.to - m.from) * t);
            m.item->setOpacity(m.opacityFrom + (m.opacityTo - m.opacityFrom) * t);
        }
        for (auto* item : m_dyingTitles) item->setOpacity(1.0 - t);
        for (const Fade& f : m_edgeFades)
            f.item->setOpacity(f.opacityFrom + (f.opacityTo - f.opacityFrom) * t);
        for (auto* item : m_dyingEdges) item->setOpacity(1.0 - t);
        updateEdgePaths();
    });
    connect(&m_ticker, &QVariantAnimation::finished, this, [this]() { finishTransition(); });
}

SceneBuilder::Target SceneBuilder::computeTarget(const TStep& step,
                                                 const sceneproj::Projection& projection) const
{
    Target target;
    QHash<QString, QString> anchor;  // objectId -> first cell id
    QSet<QString> cellIds;
    QSet<QString> drawn;  // objects already covered by a multi-object structure
    double y = 0.0;
    double maxWidth = 0.0;
    const QFontMetricsF titleMetrics(titleFont());

    for (const auto& group : projection.visibleGroups) {
        const TObject* root = step.findObject(group.rootId);
        if (!root) continue;
        const dsl::Layout layout = dsl::layoutGroup(step, group);
        const QString objId = QString::fromStdString(group.rootId);

        const QString title = objectTitle(*root, group);
        target.titles.push_back({objId, title, QPointF(0.0, y)});
        // A long STL type name is often wider than the structure it labels.
        maxWidth = qMax(maxWidth, titleMetrics.horizontalAdvance(title));

        for (const auto& cell : layout.cells) {
            dsl::Cell placed = cell;
            placed.pos.y += y + kTitleH;
            target.cells.push_back(placed);
            const QString id = QString::fromStdString(placed.id);
            cellIds.insert(id);
            if (!anchor.contains(objId)) anchor.insert(objId, id);
        }
        // Every member points at the structure's first cell, so a reference from
        // outside lands on the structure rather than on a detached node box.
        for (const auto& id : group.members) {
            const QString memberId = QString::fromStdString(id);
            drawn.insert(memberId);
            if (!anchor.contains(memberId) && anchor.contains(objId))
                anchor.insert(memberId, anchor.value(objId));
            const QString nodeCell = memberId + QStringLiteral("/node");
            if (cellIds.contains(nodeCell)) anchor.insert(memberId, nodeCell);
        }
        for (const auto& e : layout.edges) {
            target.links.push_back({QString::fromStdString(e.fromId),
                                    QString::fromStdString(e.toId),
                                    QString::fromStdString(e.label),
                                    QString::fromStdString(e.kind)});
        }

        y += kTitleH + layout.height + kObjectGap;
        maxWidth = qMax(maxWidth, layout.width);
    }

    // Resolved after every object has an anchor, so forward references work.
    for (const auto& obj : step.objects) {
        const QString objId = QString::fromStdString(obj.id);
        // Pointer fields inside a drawn structure are already arrows.
        if (drawn.contains(objId) && cellIds.contains(objId + QStringLiteral("/node"))) continue;
        for (const auto& e : obj.elements) {
            if (!e.value.isRef()) continue;
            const QString toObj = QString::fromStdString(e.value.targetId());
            if (!anchor.contains(toObj)) continue;
            const QString fromCell = objId + "/" + QString::fromStdString(e.key);
            if (!cellIds.contains(fromCell)) continue;
            target.links.push_back({fromCell, anchor.value(toObj),
                                    QString::fromStdString(e.key), QString::fromLatin1(ek::Ref)});
        }
    }

    // Deduplicate: a layout edge and a reference edge can describe the same link.
    QSet<QString> seen;
    QVector<Link> unique;
    for (const auto& l : target.links) {
        const QString key = l.from + ">" + l.to + ":" + l.kind;
        if (seen.contains(key)) continue;
        seen.insert(key);
        unique.push_back(l);
    }
    target.links = unique;

    double width = qMax(maxWidth, 160.0);
    bool hasRef = false;
    for (const auto& l : target.links)
        if (l.kind == QLatin1String(ek::Ref)) hasRef = true;
    if (hasRef) {
        target.laneX = width + 24.0;
        width = target.laneX + 8.0;
    }
    target.bounds = QRectF(0, 0, width, qMax(y - kObjectGap, 40.0));
    return target;
}

void SceneBuilder::clear()
{
    m_ticker.stop();
    m_moves.clear();
    m_dying.clear();
    m_titleMoves.clear();
    m_dyingTitles.clear();
    m_edgeFades.clear();
    m_dyingEdges.clear();
    if (m_scene) m_scene->clear();  // owns and deletes every item
    m_cells.clear();
    m_titles.clear();
    m_edges.clear();
    m_lastStep = -1;
}

void SceneBuilder::rebuild(QGraphicsScene* scene, const TStep& step,
                           const sceneproj::Projection& projection)
{
    m_scene = scene;
    clear();
    const Target target = computeTarget(step, projection);

    for (const auto& t : target.titles) {
        auto* item = m_scene->addSimpleText(t.text, titleFont());
        item->setPos(t.pos);
        item->setBrush(dsitems::titleColor());
        m_titles.insert(t.id, item);
    }
    for (const auto& spec : target.cells) {
        auto* item = new CellItem(spec);
        m_scene->addItem(item);
        m_cells.insert(item->cellId(), item);
    }
    rebuildEdges(target.links, target.laneX, false);
    m_bounds = target.bounds;
    m_scene->setSceneRect(target.bounds.adjusted(-16, -16, 24, 24));
    m_lastStep = step.stepIndex;
    updateEdgePaths();
}

void SceneBuilder::rebuildEdges(const QVector<Link>& links, double laneX, bool animate)
{
    const auto keyOf = [](const QString& from, const QString& to, const QString& kind) {
        return from + ">" + to + ":" + kind;
    };
    QSet<QString> wanted;
    for (const auto& link : links) {
        if (m_cells.contains(link.from) && m_cells.contains(link.to))
            wanted.insert(keyOf(link.from, link.to, link.kind));
    }

    QVector<EdgeItem*> kept;
    QSet<QString> existing;
    for (auto* edge : m_edges) {
        const QString key = keyOf(edge->fromId(), edge->toId(), edge->kind());
        if (!wanted.contains(key)) {
            m_dyingEdges.push_back(edge);
            continue;
        }
        existing.insert(key);
        edge->setLane(laneX);
        kept.push_back(edge);
        if (animate) m_edgeFades.push_back({edge, edge->opacity(), 1.0});
    }
    m_edges = kept;

    for (const auto& link : links) {
        if (!m_cells.contains(link.from) || !m_cells.contains(link.to)) continue;
        const QString key = keyOf(link.from, link.to, link.kind);
        if (existing.contains(key)) continue;
        auto* item = new EdgeItem(link.from, link.to, link.label, link.kind);
        item->setLane(laneX);
        if (animate) {
            item->setOpacity(0.0);
            m_edgeFades.push_back({item, 0.0, 1.0});
        }
        m_scene->addItem(item);
        m_edges.push_back(item);
    }
}

void SceneBuilder::updateEdgePaths()
{
    const auto cellFor = [this](const QString& id) -> CellItem* {
        if (auto* item = m_cells.value(id, nullptr)) return item;
        for (auto* item : m_dying)
            if (item->cellId() == id) return item;
        return nullptr;
    };
    const auto update = [&cellFor](EdgeItem* edge) {
        CellItem* from = cellFor(edge->fromId());
        CellItem* to = cellFor(edge->toId());
        if (from && to) edge->updatePath(from->sceneRect(), to->sceneRect());
    };
    for (auto* edge : m_edges) update(edge);
    for (auto* edge : m_dyingEdges) update(edge);
}

void SceneBuilder::syncTitles(const QVector<Title>& titles, bool animate)
{
    QSet<QString> wanted;
    for (const auto& t : titles) {
        wanted.insert(t.id);
        auto* item = m_titles.value(t.id, nullptr);
        if (!item) {
            item = m_scene->addSimpleText(t.text, titleFont());
            item->setBrush(dsitems::titleColor());
            m_titles.insert(t.id, item);
            if (animate) {
                const QPointF from = t.pos + QPointF(0.0, 4.0);
                item->setPos(from);
                item->setOpacity(0.0);
                m_titleMoves.push_back({item, from, t.pos, 0.0, 1.0});
                continue;
            }
        } else {
            item->setText(t.text);
        }
        if (animate) {
            m_titleMoves.push_back({item, item->pos(), t.pos, item->opacity(), 1.0});
        } else {
            item->setPos(t.pos);
            item->setOpacity(1.0);
        }
    }
    const QStringList existing = m_titles.keys();
    for (const auto& id : existing) {
        if (wanted.contains(id)) continue;
        m_dyingTitles.push_back(m_titles.take(id));
    }
}

void SceneBuilder::finishTransition()
{
    for (const Move& m : m_moves) {
        m.item->setPos(m.to);
        m.item->setOpacity(m.opacityTo);
        m.item->setEmphasis(m.emphasisTo);
    }
    m_moves.clear();
    for (const TitleMove& m : m_titleMoves) {
        m.item->setPos(m.to);
        m.item->setOpacity(m.opacityTo);
    }
    m_titleMoves.clear();
    for (const Fade& f : m_edgeFades) f.item->setOpacity(f.opacityTo);
    m_edgeFades.clear();

    for (CellItem* item : m_dying) {
        m_scene->removeItem(item);
        delete item;
    }
    m_dying.clear();
    for (auto* item : m_dyingTitles) {
        m_scene->removeItem(item);
        delete item;
    }
    m_dyingTitles.clear();
    for (auto* item : m_dyingEdges) {
        m_scene->removeItem(item);
        delete item;
    }
    m_dyingEdges.clear();
    updateEdgePaths();
}

void SceneBuilder::finish()
{
    m_ticker.stop();
    finishTransition();
}

void SceneBuilder::setLightExport(bool light)
{
    dsitems::setLightExport(light);
    for (auto* item : m_titles) item->setBrush(dsitems::titleColor());
    if (m_scene) m_scene->update();
}

bool SceneBuilder::applyDiff(QGraphicsScene* scene, const TStep& step, bool animate,
                             const sceneproj::Projection& projection)
{
    if (m_scene != scene || m_lastStep < 0 || step.stepIndex != m_lastStep + 1) return false;

    // A new step arriving mid-transition snaps the old one to its end state.
    finish();

    const Target target = computeTarget(step, projection);
    QHash<QString, dsl::Cell> wanted;
    for (const auto& spec : target.cells) wanted.insert(QString::fromStdString(spec.id), spec);

    const QStringList existing = m_cells.keys();
    for (const auto& id : existing) {
        if (wanted.contains(id)) continue;
        m_dying.push_back(m_cells.take(id));
    }

    syncTitles(target.titles, animate);

    for (const auto& spec : target.cells) {
        const QString id = QString::fromStdString(spec.id);
        const QPointF pos(spec.pos.x, spec.pos.y);
        CellItem* item = m_cells.value(id, nullptr);
        if (!item) {
            item = new CellItem(spec);
            m_scene->addItem(item);
            m_cells.insert(id, item);
            if (animate) {
                const QPointF from = pos + QPointF(0.0, 4.0);
                item->setPos(from);
                item->setOpacity(0.0);
                m_moves.push_back({item, from, pos, 0.0, 1.0, 0.0, 0.0});
            }
            continue;
        }
        const bool changed = item->text() != QString::fromStdString(spec.text);
        item->updateSpec(spec);
        if (animate) {
            if (changed) item->setEmphasis(1.0);
            m_moves.push_back({item, item->pos(), pos, item->opacity(), 1.0,
                               item->emphasis(), 0.0});
        } else {
            item->setPos(pos);
            item->setOpacity(1.0);
            item->setEmphasis(0.0);
        }
    }

    rebuildEdges(target.links, target.laneX, animate);
    m_bounds = target.bounds;
    m_scene->setSceneRect(target.bounds.adjusted(-16, -16, 24, 24));
    m_lastStep = step.stepIndex;

    const bool hasTransition = !m_moves.isEmpty() || !m_dying.isEmpty()
                               || !m_titleMoves.isEmpty() || !m_dyingTitles.isEmpty()
                               || !m_edgeFades.isEmpty() || !m_dyingEdges.isEmpty();
    if (animate && hasTransition) m_ticker.start();
    else finishTransition();
    return true;
}