#include "ds_items.h"
#include "theme.h"

#include <QFont>
#include <cmath>
#include <QFontMetricsF>
#include <QPainter>
#include <QPen>
#include <QPolygonF>

namespace {

bool g_lightExport = false;

QColor mixColor(const QColor& from, const QColor& to, qreal t)
{
    return QColor::fromRgbF(from.redF() + (to.redF() - from.redF()) * t,
                            from.greenF() + (to.greenF() - from.greenF()) * t,
                            from.blueF() + (to.blueF() - from.blueF()) * t);
}

QColor edgeColor(const QString& kind, bool light)
{
    if (kind == QLatin1String("next")) return QColor(light ? "#2563EB" : "#60A5FA");
    if (kind == QLatin1String("left") || kind == QLatin1String("right"))
        return QColor(light ? "#059669" : "#34D399");
    if (kind == QLatin1String("entry")) return QColor(light ? "#8B5CF6" : "#A78BFA");
    if (kind == QLatin1String("prev")) return QColor(light ? "#D97706" : "#FBBF24");
    if (kind == QLatin1String("adj")) return QColor(light ? "#0284C7" : "#38BDF8");
    return QColor(light ? "#64748B" : "#A4B0C2");
}

}  // namespace

namespace dsitems {

void setLightExport(bool light)
{
    g_lightExport = light;
}

QColor titleColor()
{
    return g_lightExport ? QColor("#334155") : Theme::text();
}

}  // namespace dsitems

namespace {

QString roleMarker(const QString& role)
{
    if (role == "head") return QStringLiteral("head");
    if (role == "tail") return QStringLiteral("tail");
    if (role == "top") return QStringLiteral("top");
    if (role == "front") return QStringLiteral("front");
    if (role == "rear") return QStringLiteral("rear");
    if (role == "root") return QStringLiteral("root");
    if (role == "bucket") return QStringLiteral("bucket");
    if (role == "current") return QStringLiteral("cur");
    return QString();
}

QString elide(const QString& text, double width, const QFont& font)
{
    return QFontMetricsF(font).elidedText(text, Qt::ElideRight, width);
}

// Filled separately from the stroked line.
QPainterPath arrowHead(const QPointF& tail, const QPointF& tip)
{
    const QLineF line(tail, tip);
    const double angle = std::atan2(-line.dy(), line.dx());
    const double size = 7.0;
    const QPointF p1 = tip - QPointF(std::cos(angle + 0.4) * size, -std::sin(angle + 0.4) * size);
    const QPointF p2 = tip - QPointF(std::cos(angle - 0.4) * size, -std::sin(angle - 0.4) * size);
    QPainterPath head;
    head.moveTo(tip);
    head.lineTo(p1);
    head.lineTo(p2);
    head.closeSubpath();
    return head;
}

// Where the centre-to-centre ray leaves a box, so a chord touches both rims.
QPointF rimPoint(const QRectF& box, const QPointF& toward)
{
    const QPointF c = box.center();
    const QPointF d = toward - c;
    if (qFuzzyIsNull(d.x()) && qFuzzyIsNull(d.y())) return c;
    const double sx = qFuzzyIsNull(d.x()) ? 1e9 : (box.width() / 2.0) / qAbs(d.x());
    const double sy = qFuzzyIsNull(d.y()) ? 1e9 : (box.height() / 2.0) / qAbs(d.y());
    return c + d * qMin(sx, sy);
}

}  // namespace

CellItem::CellItem(const dsl::Cell& spec, QGraphicsItem* parent)
    : QGraphicsObject(parent)
    , m_id(QString::fromStdString(spec.id))
    , m_text(QString::fromStdString(spec.text))
    , m_caption(QString::fromStdString(spec.caption))
    , m_role(QString::fromStdString(spec.role))
    , m_w(spec.width)
    , m_h(spec.height)
    , m_isKey(spec.isKey)
    , m_isRef(spec.isRef)
    , m_roleRight(spec.roleRight)
{
    setPos(spec.pos.x, spec.pos.y);
    setZValue(1);
}

QRectF CellItem::boundingRect() const
{
    const double extra = m_roleRight ? dsl::kRoleW : 0.0;
    return QRectF(-1.0, -dsl::kCaptionH - 1.0, m_w + extra + 2.0,
                  m_h + dsl::kCaptionH + dsl::kRoleH + 2.0);
}

QRectF CellItem::sceneRect() const
{
    return QRectF(pos().x(), pos().y(), m_w, m_h);
}

void CellItem::updateSpec(const dsl::Cell& spec)
{
    m_text = QString::fromStdString(spec.text);
    m_caption = QString::fromStdString(spec.caption);
    m_role = QString::fromStdString(spec.role);
    m_isRef = spec.isRef;
    m_roleRight = spec.roleRight;
    prepareGeometryChange();
    m_w = spec.width;
    m_h = spec.height;
    update();
}

void CellItem::setEmphasis(qreal emphasis)
{
    m_emphasis = qBound<qreal>(0.0, emphasis, 1.0);
    update();
}

void CellItem::paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*)
{
    painter->setRenderHint(QPainter::Antialiasing, true);

    QFont valueFont = painter->font();
    valueFont.setPointSizeF(10.0);
    QFont smallFont = valueFont;
    smallFont.setPointSizeF(7.5);

    if (!m_caption.isEmpty()) {
        painter->setFont(smallFont);
        painter->setPen(g_lightExport ? QColor("#64748B") : Theme::mutedText());
        painter->drawText(QRectF(0, -dsl::kCaptionH, m_w, dsl::kCaptionH),
                          Qt::AlignHCenter | Qt::AlignVCenter,
                          elide(m_caption, m_w, smallFont));
    }

    QColor fill = m_isKey ? (g_lightExport ? QColor("#EDE9FE") : Theme::sceneKeyCell())
                          : (g_lightExport ? QColor("#FFFFFF") : Theme::sceneCell());
    QColor border = m_isKey ? QColor(g_lightExport ? "#8B5CF6" : "#A78BFA")
                            : (g_lightExport ? QColor("#94A3B8") : Theme::sceneBorder());
    if (m_isRef) {
        fill = g_lightExport ? QColor("#EFF6FF") : Theme::sceneRefCell();
        border = QColor(g_lightExport ? "#3B82F6" : "#60A5FA");
    }
    if (m_emphasis > 0.0) {
        fill = mixColor(fill, QColor(g_lightExport ? "#FEF3C7" : "#5B4318"), m_emphasis);
        border = mixColor(border, QColor("#F59E0B"), m_emphasis);
    }

    const QRectF box(0, 0, m_w, m_h);
    painter->setPen(QPen(border, 1.2 + 0.8 * m_emphasis));
    painter->setBrush(fill);
    painter->drawRoundedRect(box, 6, 6);

    painter->setFont(valueFont);
    painter->setPen(g_lightExport ? QColor("#111827") : Theme::text());
    painter->drawText(box.adjusted(4, 0, -4, 0), Qt::AlignCenter,
                      elide(m_text, m_w - 8, valueFont));

    const QString marker = roleMarker(m_role);
    if (!marker.isEmpty()) {
        painter->setFont(smallFont);
        painter->setPen(QColor(g_lightExport ? "#B45309" : "#FBBF24"));
        if (m_roleRight) {
            painter->drawText(QRectF(m_w + 4, 0, dsl::kRoleW, m_h),
                              Qt::AlignLeft | Qt::AlignVCenter, marker);
        } else {
            painter->drawText(QRectF(0, m_h + 1, m_w, dsl::kRoleH),
                              Qt::AlignHCenter | Qt::AlignVCenter, marker);
        }
    }
}

EdgeItem::EdgeItem(const QString& fromId, const QString& toId, const QString& label,
                   const QString& kind)
    : m_from(fromId), m_to(toId), m_label(label), m_kind(kind)
{
    setZValue(0);
    setPen(QPen(edgeColor(kind, false), 1.6));
    setBrush(Qt::NoBrush);
}

QRectF EdgeItem::boundingRect() const
{
    return QGraphicsPathItem::boundingRect().adjusted(-8, -8, 8, 8);
}

void EdgeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*)
{
    const QColor color = edgeColor(m_kind, g_lightExport);
    painter->setPen(QPen(color, 1.6));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(path());
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    painter->drawPath(m_head);
}

void EdgeItem::updatePath(const QRectF& from, const QRectF& to)
{
    const QPointF a = from.center();
    const QPointF b = to.center();

    if (from == to) {
        // Self-loop: a small arc above the box, which a straight line cannot show.
        const QPointF start(from.right() - 8, from.top());
        const QPointF end(from.left() + 8, from.top());
        QPainterPath path(start);
        path.cubicTo(start + QPointF(14, -30), end + QPointF(-14, -30), end);
        m_head = arrowHead(end + QPointF(-14, -30), end);
        setPath(path);
        return;
    }

    if (m_hasLane && m_kind == QLatin1String("ref")) {
        const QPointF start(from.right(), a.y());
        const QPointF end(to.right(), b.y());
        QPainterPath path(start);
        path.lineTo(m_lane, a.y());
        path.lineTo(m_lane, b.y());
        path.lineTo(end);
        m_head = arrowHead(QPointF(m_lane, b.y()), end);
        setPath(path);
        return;
    }

    if (m_kind == QLatin1String("adj")) {
        const QPointF start = rimPoint(from, b);
        const QPointF end = rimPoint(to, a);
        QPainterPath path(start);
        path.lineTo(end);
        m_head = arrowHead(start, end);
        setPath(path);
        return;
    }

    QPointF start, end;
    // Tree edges go down and chain edges go across, regardless of the actual
    // offset: a wide tree level must not turn a parent-child link into a
    // sideways arrow out of the parent's flank.
    const bool vertical = m_kind == QLatin1String("left") || m_kind == QLatin1String("right")
                          || (m_kind != QLatin1String("next") && m_kind != QLatin1String("prev")
                              && qAbs(b.x() - a.x()) < qAbs(b.y() - a.y()));
    if (!vertical) {
        start = QPointF(b.x() > a.x() ? from.right() : from.left(), a.y());
        end = QPointF(b.x() > a.x() ? to.left() : to.right(), b.y());
    } else {
        // Captions sit above the box and role markers below it; clear both so a
        // vertical arrow never runs through the text.
        start = QPointF(a.x(), b.y() > a.y() ? from.bottom() + dsl::kRoleH + 2
                                             : from.top() - dsl::kCaptionH - 2);
        end = QPointF(b.x(), b.y() > a.y() ? to.top() - dsl::kCaptionH - 2
                                           : to.bottom() + dsl::kRoleH + 2);
    }

    // A doubly linked list draws next and prev between the same pair; offset
    // prev perpendicular to the line so the two arrows stay distinguishable.
    if (m_kind == QLatin1String("prev")) {
        const QLineF axis(start, end);
        const double len = axis.length();
        if (len > 0.0) {
            const QPointF normal(-axis.dy() / len * 14.0, axis.dx() / len * 14.0);
            start += normal;
            end += normal;
        }
    }

    QPainterPath path(start);
    path.lineTo(end);
    m_head = arrowHead(start, end);
    setPath(path);
}