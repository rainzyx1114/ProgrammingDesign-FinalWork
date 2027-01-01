#include "ds_items.h"
#include "theme.h"

#include <QFont>
#include <cmath>
#include <QFontMetricsF>
#include <QPainter>
#include <QPen>
#include <QPolygonF>
#include <QTimer>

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
    m_flashTimer = new QTimer(this);
    m_flashTimer->setSingleShot(true);
    m_flashTimer->setInterval(320);
    connect(m_flashTimer, &QTimer::timeout, this, [this]() {
        m_flash = false;
        update();
    });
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

void CellItem::flash()
{
    m_flashTimer->stop();
    m_flash = !Theme::reducedMotion();
    update();
    if (m_flash) m_flashTimer->start();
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
        painter->setPen(QColor("#6B7280"));
        painter->drawText(QRectF(0, -dsl::kCaptionH, m_w, dsl::kCaptionH),
                          Qt::AlignHCenter | Qt::AlignVCenter,
                          elide(m_caption, m_w, smallFont));
    }

    QColor fill = m_isKey ? QColor("#EDE9FE") : QColor("#FFFFFF");
    QColor border = m_isKey ? QColor("#8B5CF6") : QColor("#94A3B8");
    if (m_isRef) {
        fill = QColor("#EFF6FF");
        border = QColor("#3B82F6");
    }
    if (m_flash) {
        fill = QColor("#FEF3C7");
        border = QColor("#F59E0B");
    }

    const QRectF box(0, 0, m_w, m_h);
    painter->setPen(QPen(border, m_flash ? 2.0 : 1.2));
    painter->setBrush(fill);
    painter->drawRoundedRect(box, 5, 5);

    painter->setFont(valueFont);
    painter->setPen(QColor("#111827"));
    painter->drawText(box.adjusted(4, 0, -4, 0), Qt::AlignCenter,
                      elide(m_text, m_w - 8, valueFont));

    const QString marker = roleMarker(m_role);
    if (!marker.isEmpty()) {
        painter->setFont(smallFont);
        painter->setPen(QColor("#B45309"));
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
    QColor color = kind == QLatin1String("next") ? QColor("#2563EB") : QColor("#9CA3AF");
    if (kind == QLatin1String("left") || kind == QLatin1String("right")) color = QColor("#059669");
    if (kind == QLatin1String("entry")) color = QColor("#8B5CF6");
    if (kind == QLatin1String("prev")) color = QColor("#F59E0B");
    if (kind == QLatin1String("adj")) color = QColor("#0EA5E9");
    m_color = color;
    setPen(QPen(color, 1.6));
    setBrush(Qt::NoBrush);
}

QRectF EdgeItem::boundingRect() const
{
    return QGraphicsPathItem::boundingRect().adjusted(-8, -8, 8, 8);
}

void EdgeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget)
{
    QGraphicsPathItem::paint(painter, option, widget);
    painter->setPen(Qt::NoPen);
    painter->setBrush(m_color);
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