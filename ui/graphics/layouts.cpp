#include "layouts.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>

namespace dsl {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct Adjacency {
    std::vector<std::string> labels;
    std::vector<std::vector<std::string>> rows;  // raw neighbour tokens per vertex
    std::vector<std::vector<int>> out;           // resolved indices into labels
};

Cell makeCell(const TObject& obj, const TElement& e, double x, double y,
              double w = kCellW, double h = kCellH)
{
    Cell c;
    c.id = obj.id + "/" + e.key;
    c.text = e.value.display;
    c.caption = e.key;
    c.role = e.role;
    c.pos = {x, y};
    c.width = w;
    c.height = h;
    c.isRef = e.value.isRef();
    return c;
}

// Sequential containers whose elements are drawn as plain slots.
Layout layoutGrid(const TObject& obj, int perRow)
{
    Layout out;
    if (perRow < 1) perRow = 1;
    const int n = static_cast<int>(obj.elements.size());
    const double strideX = kCellW + kGapX;
    const double strideY = kCellH + kCaptionH + kRoleH + kGapY;
    for (int i = 0; i < n; ++i) {
        const int row = i / perRow;
        const int col = i % perRow;
        out.cells.push_back(makeCell(obj, obj.elements[static_cast<size_t>(i)],
                                     col * strideX, kCaptionH + row * strideY));
    }
    const int cols = std::min(n, perRow);
    const int rows = n == 0 ? 0 : (n + perRow - 1) / perRow;
    out.width = cols > 0 ? cols * strideX - kGapX : 0.0;
    out.height = rows > 0 ? kCaptionH + rows * strideY - kGapY : 0.0;
    return out;
}

// One box per pointer node: the scalar fields become the label, the pointer
// fields become arrows, which is what makes the structure readable.
Cell nodeCell(const TObject& obj, double x, double y)
{
    static const std::set<std::string> pointers = {"next", "prev", "left", "right",
                                                   "parent", "children", "adj"};
    Cell c;
    c.id = obj.id + "/node";
    std::string text;
    for (const auto& e : obj.elements) {
        // A null pointer is still a pointer: it belongs in the arrows, not the label.
        if (e.value.isRef() || pointers.count(e.key)) continue;
        if (!text.empty()) text += ", ";
        text += e.key + "=" + e.value.display;
        if (text.size() > 48) {
            text += ", ...";
            break;
        }
    }
    c.text = text.empty() ? obj.typeName : text;
    c.caption = obj.id;
    c.pos = {x, y};
    c.width = kNodeW;
    c.height = kCellH;
    return c;
}

// A hash entry reads as "key : value"; any other chained node falls back to the
// generic field label.
std::string entryText(const TObject& obj)
{
    const TElement* key = obj.find("key");
    const TElement* value = obj.find("value");
    if (key && value && !value->value.isRef())
        return key->value.display + " : " + value->value.display;
    return nodeCell(obj, 0.0, 0.0).text;
}

std::string pointerTarget(const TObject& obj, const std::string& name)
{
    const TElement* e = obj.find(name);
    if (!e || !e->value.isRef()) return "";
    return e->value.targetId();
}

// Vertex labels plus outgoing edges, resolved against the label set so a
// neighbour that names no known vertex is dropped rather than invented.
Adjacency adjacencyOf(const TStep& step, const TObject& obj)
{
    Adjacency adj;
    std::map<std::string, int> indexOf;
    for (const auto& e : obj.elements) {
        if (static_cast<int>(adj.labels.size()) >= kMaxGraphNodes) break;
        indexOf[e.key] = static_cast<int>(adj.labels.size());
        adj.labels.push_back(e.key);
        adj.rows.push_back({});
        if (!e.value.isRef()) continue;
        const TObject* row = step.findObject(e.value.targetId());
        if (!row) continue;
        for (const auto& n : row->elements) adj.rows.back().push_back(n.value.display);
    }
    adj.out.resize(adj.labels.size());
    for (size_t i = 0; i < adj.rows.size(); ++i) {
        for (const auto& token : adj.rows[i]) {
            auto it = indexOf.find(token);
            if (it != indexOf.end()) adj.out[i].push_back(it->second);
        }
    }
    return adj;
}

}  // namespace

Layout layoutArray(const TObject& obj, int perRow)
{
    return layoutGrid(obj, perRow);
}

Layout layoutMap(const TObject& obj)
{
    Layout out;
    const double keyW = kCellW * 1.4;
    const double valW = kCellW * 1.8;
    const double strideY = kCellH + kCaptionH + kGapY;
    double y = kCaptionH;
    for (const auto& e : obj.elements) {
        Cell key = makeCell(obj, e, 0.0, y, keyW);
        key.id = obj.id + "/" + e.key + "#k";
        key.text = e.key;
        key.caption.clear();
        key.isKey = true;
        key.isRef = false;

        Cell val = makeCell(obj, e, keyW + kGapX * 3, y, valW);
        val.caption.clear();
        out.cells.push_back(key);
        out.cells.push_back(val);
        out.edges.push_back({key.id, val.id, "", ek::Entry});
        y += strideY;
    }
    out.width = obj.elements.empty() ? 0.0 : keyW + kGapX * 3 + valW;
    out.height = obj.elements.empty() ? 0.0 : y - kGapY;
    return out;
}

Layout layoutStack(const TObject& obj)
{
    Layout out;
    const double strideY = kCellH + kCaptionH + kGapY;
    const int n = static_cast<int>(obj.elements.size());
    // Bottom of the stack at the bottom of the scene, so pushing grows upward.
    for (int i = 0; i < n; ++i) {
        const auto& e = obj.elements[static_cast<size_t>(i)];
        const double y = kCaptionH + (n - 1 - i) * strideY;
        Cell c = makeCell(obj, e, 0.0, y, kCellW * 1.6);
        c.roleRight = true;
        out.cells.push_back(c);
    }
    out.width = n > 0 ? kCellW * 1.6 + kRoleW : 0.0;
    out.height = n > 0 ? kCaptionH + n * strideY - kGapY : 0.0;
    return out;
}

Layout layoutQueue(const TObject& obj)
{
    Layout out;
    const double strideX = kCellW + kGapX;
    const int n = static_cast<int>(obj.elements.size());
    for (int i = 0; i < n; ++i) {
        out.cells.push_back(makeCell(obj, obj.elements[static_cast<size_t>(i)],
                                     i * strideX, kCaptionH));
    }
    out.width = n > 0 ? n * strideX - kGapX : 0.0;
    out.height = n > 0 ? kCaptionH + kCellH + kRoleH : 0.0;
    return out;
}

Layout layoutHeap(const TObject& obj)
{
    Layout out;
    const int n = static_cast<int>(obj.elements.size());
    if (n == 0) return out;

    const double levelH = kCellH + kCaptionH + kRoleH + 26.0;
    const double strideX = kCellW + kGapX * 2;

    // Subtree width by index: a complete tree, so the spans are known without
    // walking pointers, but memoising keeps it O(n) rather than O(n log n).
    std::vector<double> widths(static_cast<size_t>(n), 0.0);
    for (int i = n - 1; i >= 0; --i) {
        const int l = 2 * i + 1;
        const int r = 2 * i + 2;
        double w = strideX;
        if (l < n && r < n) w = widths[l] + widths[r];
        else if (l < n) w = widths[l];
        widths[static_cast<size_t>(i)] = std::max(w, strideX);
    }

    std::function<void(int, double, int)> place = [&](int i, double x0, int depth) {
        if (i >= n) return;
        const double span = widths[static_cast<size_t>(i)];
        Cell c = makeCell(obj, obj.elements[static_cast<size_t>(i)],
                          x0 + (span - kCellW) / 2.0, kCaptionH + depth * levelH);
        if (depth == 0) c.role = role::Top;
        out.cells.push_back(c);
        const int l = 2 * i + 1;
        const int r = 2 * i + 2;
        if (l < n) {
            place(l, x0, depth + 1);
            out.edges.push_back({c.id, obj.id + "/" + obj.elements[static_cast<size_t>(l)].key,
                                 "", ek::Left});
        }
        if (r < n) {
            place(r, x0 + widths[static_cast<size_t>(l)], depth + 1);
            out.edges.push_back({c.id, obj.id + "/" + obj.elements[static_cast<size_t>(r)].key,
                                 "", ek::Right});
        }
    };
    place(0, 0.0, 0);

    double maxX = 0.0;
    double maxY = 0.0;
    for (const auto& c : out.cells) {
        maxX = std::max(maxX, c.pos.x + c.width);
        maxY = std::max(maxY, c.pos.y + c.height + kRoleH);
    }
    out.width = maxX;
    out.height = maxY;
    return out;
}

Layout layoutObject(const TObject& obj)
{
    if (obj.elements.empty()) {
        // A bare heading with nothing under it reads as a rendering failure.
        Layout out;
        Cell c;
        c.id = obj.id + "/empty";
        c.text = "（空）";
        c.pos = {0.0, kCaptionH};
        c.width = kCellW;
        c.height = kCellH;
        out.cells.push_back(c);
        out.width = kCellW;
        out.height = kCaptionH + kCellH;
        return out;
    }
    const std::string& kind = obj.kind.empty() ? obj.kindHint : obj.kind;
    if (kind == ck::Stack) return layoutStack(obj);
    if (kind == ck::Heap) return layoutHeap(obj);
    if (kind == ck::Queue || kind == ck::Deque) return layoutQueue(obj);
    if (kind == ck::HashMap || kind == ck::Map) return layoutMap(obj);
    if (kind == ck::Set) return layoutGrid(obj, 12);
    return layoutGrid(obj, 16);
}

Layout layoutLinkedList(const TStep& step, const infer::Group& group)
{
    Layout out;
    const double strideX = kNodeW + 46.0;
    double x = 0.0;
    std::string prevId;
    for (size_t i = 0; i < group.members.size(); ++i) {
        const TObject* obj = step.findObject(group.members[i]);
        if (!obj) continue;
        Cell c = nodeCell(*obj, x, kCaptionH);
        if (i == 0) c.role = role::Head;
        if (i + 1 == group.members.size()) c.role = role::Tail;
        out.cells.push_back(c);
        if (!prevId.empty()) out.edges.push_back({prevId, c.id, "next", ek::Next});
        const std::string prev = pointerTarget(*obj, "prev");
        if (!prev.empty() && i > 0)
            out.edges.push_back({c.id, prev + "/node", "prev", ek::Prev});
        prevId = c.id;
        x += strideX;
    }
    out.width = out.cells.empty() ? 0.0 : x - 46.0;
    out.height = out.cells.empty() ? 0.0 : kCaptionH + kCellH + kRoleH;
    return out;
}

Layout layoutTree(const TStep& step, const infer::Group& group)
{
    Layout out;
    if (group.members.empty()) return out;

    const double levelH = kCellH + kCaptionH + kRoleH + 26.0;

    std::map<std::string, double> widths;
    std::set<std::string> visiting;

    // Subtree width, memoised. A cycle would recurse forever, so the guard also
    // makes a malformed "tree" degrade to a finite drawing instead of hanging.
    std::function<double(const std::string&)> widthOf = [&](const std::string& id) -> double {
        if (id.empty()) return 0.0;
        auto it = widths.find(id);
        if (it != widths.end()) return it->second;
        const TObject* obj = step.findObject(id);
        if (!obj || visiting.count(id)) return kNodeW;
        visiting.insert(id);
        const double l = widthOf(pointerTarget(*obj, "left"));
        const double r = widthOf(pointerTarget(*obj, "right"));
        visiting.erase(id);
        double w = kNodeW;
        if (l > 0.0 && r > 0.0) w = l + kGapX * 2 + r;
        else if (l > 0.0) w = l;
        else if (r > 0.0) w = r;
        widths[id] = w;
        return w;
    };

    std::set<std::string> placed;
    std::function<void(const std::string&, double, int)> place =
        [&](const std::string& id, double x0, int depth) {
            if (id.empty() || placed.count(id)) return;
            const TObject* obj = step.findObject(id);
            if (!obj) return;
            placed.insert(id);

            const std::string l = pointerTarget(*obj, "left");
            const std::string r = pointerTarget(*obj, "right");
            const double wl = widthOf(l);
            const double wr = widthOf(r);
            const double span = std::max(widthOf(id), kNodeW);

            Cell c = nodeCell(*obj, x0 + (span - kNodeW) / 2.0, kCaptionH + depth * levelH);
            if (depth == 0) c.role = role::Root;
            out.cells.push_back(c);

            if (wl > 0.0) {
                place(l, x0, depth + 1);
                out.edges.push_back({c.id, l + "/node", "left", ek::Left});
            }
            if (wr > 0.0) {
                place(r, x0 + (wl > 0.0 ? wl + kGapX * 2 : 0.0), depth + 1);
                out.edges.push_back({c.id, r + "/node", "right", ek::Right});
            }
        };

    place(group.rootId, 0.0, 0);

    double maxX = 0.0;
    double maxY = 0.0;
    for (const auto& c : out.cells) {
        maxX = std::max(maxX, c.pos.x + c.width);
        maxY = std::max(maxY, c.pos.y + c.height + kRoleH);
    }
    out.width = maxX;
    out.height = maxY;
    return out;
}

Layout layoutGraphCircular(const TStep& step, const TObject& obj)
{
    Layout out;
    const Adjacency adj = adjacencyOf(step, obj);
    const int n = static_cast<int>(adj.labels.size());
    if (n == 0) return out;

    // Radius chosen so neighbouring vertices never touch: the chord between
    // adjacent slots must clear one box plus a gap.
    const double spacing = kCellW + kRoleW + 10.0;
    const double radius = n < 2 ? 0.0 : spacing / (2.0 * std::sin(kPi / n));
    const double cx = radius + kCellW / 2.0;
    const double cy = radius + kCellH / 2.0 + kCaptionH;

    for (int i = 0; i < n; ++i) {
        const double angle = -kPi / 2.0 + 2.0 * kPi * i / n;
        Cell c;
        c.id = obj.id + "/v" + std::to_string(i);
        c.text = adj.labels[static_cast<size_t>(i)];
        c.isKey = true;
        c.role = obj.elements[static_cast<size_t>(i)].role;
        c.roleRight = true;
        c.pos = {cx + radius * std::cos(angle) - kCellW / 2.0,
                 cy + radius * std::sin(angle) - kCellH / 2.0};
        c.width = kCellW;
        c.height = kCellH;
        out.cells.push_back(c);
    }
    for (int i = 0; i < n; ++i) {
        for (int j : adj.out[static_cast<size_t>(i)]) {
            out.edges.push_back({obj.id + "/v" + std::to_string(i),
                                 obj.id + "/v" + std::to_string(j), "", ek::Adj});
        }
    }
    out.width = 2.0 * radius + kCellW + kRoleW;
    out.height = 2.0 * radius + kCellH + kCaptionH;
    return out;
}

Layout layoutGraphMatrix(const TStep& step, const TObject& obj)
{
    Layout out;
    const int n = std::min(static_cast<int>(obj.elements.size()), kMaxGraphNodes);
    if (n == 0) return out;

    const double strideX = kCellW + kGapX;
    const double strideY = kCellH + kCaptionH + kGapY;

    // Column headers, then one labelled row per vertex.
    for (int j = 0; j < n; ++j) {
        Cell h;
        h.id = obj.id + "/hc" + std::to_string(j);
        h.text = std::to_string(j);
        h.isKey = true;
        h.pos = {(j + 1) * strideX, kCaptionH};
        h.width = kCellW;
        h.height = kCellH;
        out.cells.push_back(h);
    }
    for (int i = 0; i < n; ++i) {
        const double y = kCaptionH + (i + 1) * strideY;
        Cell label;
        label.id = obj.id + "/hr" + std::to_string(i);
        label.text = obj.elements[static_cast<size_t>(i)].key;
        label.isKey = true;
        label.pos = {0.0, y};
        label.width = kCellW;
        label.height = kCellH;
        out.cells.push_back(label);

        const TObject* row = nullptr;
        const TValue& v = obj.elements[static_cast<size_t>(i)].value;
        if (v.isRef()) row = step.findObject(v.targetId());
        for (int j = 0; j < n; ++j) {
            Cell c;
            c.id = obj.id + "/m" + std::to_string(i) + "," + std::to_string(j);
            c.text = row && static_cast<size_t>(j) < row->elements.size()
                         ? row->elements[static_cast<size_t>(j)].value.display
                         : std::string("-");
            c.pos = {(j + 1) * strideX, y};
            c.width = kCellW;
            c.height = kCellH;
            out.cells.push_back(c);
        }
    }
    out.width = (n + 1) * strideX - kGapX;
    out.height = kCaptionH + (n + 1) * strideY - kGapY;
    return out;
}

Layout layoutHashBuckets(const TStep& step, const TObject& obj)
{
    Layout out;
    const double keyW = kCellW;
    const double strideX = kNodeW + kGapX;
    const double strideY = kCellH + kCaptionH + kGapY;
    double y = kCaptionH;
    double maxX = 0.0;

    for (const auto& e : obj.elements) {
        Cell bucket;
        bucket.id = obj.id + "/b" + e.key;
        bucket.text = e.key;
        bucket.caption = "bucket";
        bucket.isKey = true;
        bucket.pos = {0.0, y};
        bucket.width = keyW;
        bucket.height = kCellH;
        out.cells.push_back(bucket);

        // A bucket holds either a plain list of values or the head of a user
        // chain; both are walked into the same horizontal row.
        std::vector<std::string> texts;
        std::string prevId = bucket.id;
        if (!e.value.isRef()) {
            // A scalar slot still has a value; dropping it would make an override
            // to the bucket view look like data loss. An empty bucket has none.
            if (e.value.kind != vk::None && !e.value.display.empty())
                texts.push_back(e.value.display);
        } else {
            const TObject* head = step.findObject(e.value.targetId());
            std::set<std::string> seen;
            while (head && texts.size() < 32 && !seen.count(head->id)) {
                seen.insert(head->id);
                const TElement* next = head->find("next");
                if (next) {
                    texts.push_back(entryText(*head));
                    head = next->value.isRef() ? step.findObject(next->value.targetId()) : nullptr;
                } else {
                    for (const auto& item : head->elements) texts.push_back(item.value.display);
                    head = nullptr;
                }
            }
        }
        for (size_t i = 0; i < texts.size(); ++i) {
            Cell c;
            c.id = obj.id + "/b" + e.key + "/" + std::to_string(i);
            c.text = texts[i];
            c.pos = {keyW + kGapX * 3 + i * strideX, y};
            c.width = kNodeW;
            c.height = kCellH;
            out.cells.push_back(c);
            out.edges.push_back({prevId, c.id, "", ek::Next});
            prevId = c.id;
        }
        maxX = std::max(maxX, keyW + kGapX * 3 + texts.size() * strideX);
        y += strideY;
    }
    out.width = obj.elements.empty() ? 0.0 : std::max(maxX - kGapX, keyW);
    out.height = obj.elements.empty() ? 0.0 : y - kGapY;
    return out;
}

Layout layoutCircularQueue(const TObject& obj)
{
    Layout out;
    const int n = static_cast<int>(obj.elements.size());
    if (n == 0) return out;

    // Same chord-clearance rule as the circular graph layout, widened by the
    // role marker so a front/rear label cannot land on the neighbouring slot.
    const double spacing = kCellW + kRoleW + 16.0;
    const double radius = n < 2 ? 0.0 : spacing / (2.0 * std::sin(kPi / n));
    const double cx = radius + kCellW / 2.0;
    const double cy = radius + kCellH / 2.0 + kCaptionH;

    for (int i = 0; i < n; ++i) {
        // Slot 0 at the top, indices increasing clockwise: the wrap from the last
        // slot back to slot 0 is then a visible step, not a jump across the row.
        const double angle = -kPi / 2.0 + 2.0 * kPi * i / n;
        Cell c = makeCell(obj, obj.elements[static_cast<size_t>(i)],
                          cx + radius * std::cos(angle) - kCellW / 2.0,
                          cy + radius * std::sin(angle) - kCellH / 2.0);
        c.roleRight = true;
        out.cells.push_back(c);
    }
    out.width = 2.0 * radius + kCellW + kRoleW;
    out.height = 2.0 * radius + kCellH + kCaptionH;
    return out;
}

Layout layoutGroup(const TStep& step, const infer::Group& group)
{
    const TObject* root = step.findObject(group.rootId);
    if (!root) return Layout{};
    if (group.kind == ck::CircularQueue) return layoutCircularQueue(*root);
    if (group.kind == ck::Graph) {
        return group.variant == "matrix" ? layoutGraphMatrix(step, *root)
                                         : layoutGraphCircular(step, *root);
    }
    if (group.kind == ck::HashMap && group.variant == "chained")
        return layoutHashBuckets(step, *root);
    if (group.members.size() > 1) {
        if (group.kind == ck::LinkedList) return layoutLinkedList(step, group);
        if (group.kind == ck::Tree) return layoutTree(step, group);
    }
    return layoutObject(*root);
}

}  // namespace dsl