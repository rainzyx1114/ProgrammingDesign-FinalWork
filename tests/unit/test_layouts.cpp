#include "layouts.h"
#include "structure_infer.h"
#include "test_harness.h"

namespace {

using namespace dsl;

TValue iv(int n) { return TValue::scalar(vk::Int, std::to_string(n)); }

TObject arrayObj(const std::string& id, int n, const std::string& kind = ck::Array)
{
    TObject o;
    o.id = id;
    o.typeName = "std::vector<int>";
    o.kind = kind;
    for (int i = 0; i < n; ++i)
        o.elements.push_back({std::to_string(i), "", iv(i * 10)});
    return o;
}

TStep stepOf(std::vector<TObject> objects)
{
    TStep s;
    s.objects = std::move(objects);
    return s;
}

bool overlaps(const Cell& a, const Cell& b)
{
    return a.pos.x < b.pos.x + b.width && b.pos.x < a.pos.x + a.width &&
           a.pos.y < b.pos.y + b.height && b.pos.y < a.pos.y + a.height;
}

void checkClean(const Layout& l)
{
    for (size_t i = 0; i < l.cells.size(); ++i) {
        const Cell& c = l.cells[i];
        CHECK(c.pos.x >= -1e-9);
        CHECK(c.pos.y >= -1e-9);
        CHECK(c.pos.x + c.width <= l.width + 1e-9);
        CHECK(c.pos.y + c.height <= l.height + 1e-9);
        for (size_t j = i + 1; j < l.cells.size(); ++j)
            CHECK(!overlaps(c, l.cells[j]));
    }
}

bool sameLayout(const Layout& a, const Layout& b)
{
    if (a.cells.size() != b.cells.size() || a.edges.size() != b.edges.size()) return false;
    if (a.width != b.width || a.height != b.height) return false;
    for (size_t i = 0; i < a.cells.size(); ++i) {
        const Cell& x = a.cells[i];
        const Cell& y = b.cells[i];
        if (x.id != y.id || x.text != y.text || x.role != y.role ||
            x.pos.x != y.pos.x || x.pos.y != y.pos.y)
            return false;
    }
    for (size_t i = 0; i < a.edges.size(); ++i)
        if (a.edges[i].fromId != b.edges[i].fromId || a.edges[i].toId != b.edges[i].toId)
            return false;
    return true;
}

const Cell* cellOf(const Layout& l, const std::string& id)
{
    for (const auto& c : l.cells)
        if (c.id == id) return &c;
    return nullptr;
}

double centerX(const Cell& c) { return c.pos.x + c.width / 2.0; }

// Chain n1 -> n2 -> n3 with scalar payload "val".
TStep chainStep()
{
    std::vector<TObject> objs;
    for (int i = 1; i <= 3; ++i) {
        TObject o;
        o.id = "n" + std::to_string(i);
        o.typeName = "Node";
        o.elements.push_back({"val", "", iv(i)});
        o.elements.push_back(
            {"next", "", i < 3 ? TValue::ref("n" + std::to_string(i + 1), "ptr")
                               : TValue(vk::None, "null")});
        objs.push_back(o);
    }
    return stepOf(objs);
}

// Tree r(a(c), b).
TStep treeStep()
{
    auto node = [](const std::string& id, const std::string& l, const std::string& r) {
        TObject o;
        o.id = id;
        o.typeName = "TNode";
        o.elements.push_back({"val", "", iv(1)});
        o.elements.push_back(
            {"left", "", l.empty() ? TValue(vk::None, "null") : TValue::ref(l, "ptr")});
        o.elements.push_back(
            {"right", "", r.empty() ? TValue(vk::None, "null") : TValue::ref(r, "ptr")});
        return o;
    };
    return stepOf({node("r", "a", "b"), node("a", "c", ""), node("b", "", ""),
                   node("c", "", "")});
}

// dict A->[B], B->[C], C->[] as an adjacency list.
TStep graphStep()
{
    TObject g;
    g.id = "g";
    g.typeName = "dict";
    g.kind = ck::Graph;
    TObject ra, rb, rc;
    ra.id = "ra";
    rb.id = "rb";
    rc.id = "rc";
    ra.typeName = rb.typeName = rc.typeName = "list";
    ra.elements.push_back({"0", "", TValue::scalar(vk::String, "B")});
    rb.elements.push_back({"0", "", TValue::scalar(vk::String, "C")});
    g.elements.push_back({"A", "", TValue::ref("ra", "list")});
    g.elements.push_back({"B", "", TValue::ref("rb", "list")});
    g.elements.push_back({"C", "", TValue::ref("rc", "list")});
    return stepOf({g, ra, rb, rc});
}

}  // namespace

void testLayouts()
{
    // --- array grid ---------------------------------------------------------
    {
        const TObject o = arrayObj("o1", 5);
        const Layout l = layoutArray(o);
        CHECK_EQ(l.cells.size(), 5u);
        for (int i = 0; i < 5; ++i) {
            CHECK_NEAR(l.cells[i].pos.x, i * (kCellW + kGapX), 1e-9);
            CHECK_NEAR(l.cells[i].pos.y, kCaptionH, 1e-9);
            CHECK_EQ(l.cells[i].id, "o1/" + std::to_string(i));
            CHECK_EQ(l.cells[i].caption, std::to_string(i));
        }
        CHECK_NEAR(l.width, 5 * (kCellW + kGapX) - kGapX, 1e-9);
        checkClean(l);
        CHECK(sameLayout(l, layoutArray(o)));  // determinism
    }
    {
        const Layout l = layoutArray(arrayObj("o1", 5), 2);
        CHECK_NEAR(l.cells[4].pos.x, 0.0, 1e-9);
        CHECK(l.cells[4].pos.y > l.cells[1].pos.y);
        checkClean(l);
    }
    {
        const Layout l = layoutArray(arrayObj("o1", 0));
        CHECK(l.cells.empty());
        CHECK_NEAR(l.width, 0.0, 1e-9);
    }

    // --- stack / queue --------------------------------------------------------
    {
        TObject o = arrayObj("o1", 3, ck::Stack);
        const Layout l = layoutStack(o);
        CHECK_EQ(l.cells.size(), 3u);
        const Cell* bottom = cellOf(l, "o1/0");
        const Cell* top = cellOf(l, "o1/2");
        CHECK(bottom && top && bottom->pos.y > top->pos.y);
        CHECK(top && top->roleRight);
        checkClean(l);
    }
    {
        const Layout l = layoutQueue(arrayObj("o1", 4, ck::Queue));
        CHECK_EQ(l.cells.size(), 4u);
        for (size_t i = 1; i < l.cells.size(); ++i)
            CHECK(l.cells[i].pos.x > l.cells[i - 1].pos.x);
        checkClean(l);
    }

    // --- heap ------------------------------------------------------------------
    {
        const TObject o = arrayObj("o1", 7, ck::Heap);
        const Layout l = layoutHeap(o);
        CHECK_EQ(l.cells.size(), 7u);
        CHECK_EQ(l.edges.size(), 6u);
        const Cell* root = cellOf(l, "o1/0");
        CHECK(root && root->role == role::Top);
        const Cell* c1 = cellOf(l, "o1/1");
        const Cell* c2 = cellOf(l, "o1/2");
        CHECK(root && c1 && c2);
        if (root && c1 && c2)
            CHECK_NEAR(centerX(*root), (centerX(*c1) + centerX(*c2)) / 2.0, 1e-9);
        checkClean(l);
        CHECK(sameLayout(l, layoutHeap(o)));
    }

    // --- pointer structures ------------------------------------------------------
    {
        const TStep s = chainStep();
        const auto gs = infer::groupStep(s);
        CHECK_EQ(gs.size(), 1u);
        const Layout l = layoutLinkedList(s, gs[0]);
        CHECK_EQ(l.cells.size(), 3u);
        CHECK_EQ(l.edges.size(), 2u);
        const Cell* first = cellOf(l, "n1/node");
        const Cell* last = cellOf(l, "n3/node");
        CHECK(first && first->role == role::Head);
        CHECK(last && last->role == role::Tail);
        CHECK(first && contains(first->text, "val=1"));
        CHECK_EQ(l.edges[0].kind, std::string(ek::Next));
        checkClean(l);
        CHECK(sameLayout(l, layoutLinkedList(s, gs[0])));
    }
    {
        const TStep s = treeStep();
        const auto gs = infer::groupStep(s);
        CHECK_EQ(gs.size(), 1u);
        const Layout l = layoutTree(s, gs[0]);
        CHECK_EQ(l.cells.size(), 4u);
        CHECK_EQ(l.edges.size(), 3u);
        const Cell* r = cellOf(l, "r/node");
        const Cell* a = cellOf(l, "a/node");
        const Cell* b = cellOf(l, "b/node");
        const Cell* c = cellOf(l, "c/node");
        CHECK(r && r->role == role::Root);
        CHECK(r && a && b && c);
        if (r && a && b && c) {
            CHECK_NEAR(centerX(*r), (centerX(*a) + centerX(*b)) / 2.0, 1e-9);
            CHECK(a->pos.y > r->pos.y);
            CHECK(c->pos.y > a->pos.y);
            CHECK(c->pos.x + c->width <= b->pos.x);  // disjoint subtree bands
        }
        checkClean(l);
        CHECK(sameLayout(l, layoutTree(s, gs[0])));
    }

    // --- map ---------------------------------------------------------------------
    {
        TObject o;
        o.id = "m1";
        o.kind = ck::Map;
        o.elements.push_back({"alpha", "", iv(1)});
        o.elements.push_back({"beta", "", iv(2)});
        const Layout l = layoutMap(o);
        CHECK_EQ(l.cells.size(), 4u);
        CHECK_EQ(l.edges.size(), 2u);
        const Cell* key = cellOf(l, "m1/alpha#k");
        CHECK(key && key->isKey);
        CHECK(key && key->text == "alpha");
        CHECK_EQ(l.edges[0].kind, std::string(ek::Entry));
        checkClean(l);
    }

    // --- graph ---------------------------------------------------------------------
    {
        const TStep s = graphStep();
        const TObject* g = s.findObject("g");
        const Layout l = layoutGraphCircular(s, *g);
        CHECK_EQ(l.cells.size(), 3u);
        CHECK_EQ(l.edges.size(), 2u);  // A->B, B->C; C has none
        CHECK(cellOf(l, "g/v0") && cellOf(l, "g/v0")->text == "A");
        CHECK(cellOf(l, "g/v0") && cellOf(l, "g/v0")->isKey);
        checkClean(l);
        CHECK(sameLayout(l, layoutGraphCircular(s, *g)));
    }
    {
        TObject g;
        g.id = "g";
        g.elements.push_back({"only", "", iv(0)});
        const Layout l = layoutGraphCircular(stepOf({g}), g);
        CHECK_EQ(l.cells.size(), 1u);
        checkClean(l);
    }
    {
        // 3x3 matrix with labelled headers.
        TObject g;
        g.id = "g";
        std::vector<TObject> rows;
        for (int i = 0; i < 3; ++i) {
            TObject row;
            row.id = "r" + std::to_string(i);
            for (int j = 0; j < 3; ++j)
                row.elements.push_back({std::to_string(j), "", iv(i * 3 + j)});
            g.elements.push_back({std::to_string(i), "", TValue::ref(row.id, "row")});
            rows.push_back(row);
        }
        std::vector<TObject> objs{g};
        objs.insert(objs.end(), rows.begin(), rows.end());
        const TStep s = stepOf(objs);
        const Layout l = layoutGraphMatrix(s, g);
        CHECK_EQ(l.cells.size(), 15u);  // n column headers + n * (label + n cells)
        const Cell* hc = cellOf(l, "g/hc0");
        const Cell* hr = cellOf(l, "g/hr1");
        const Cell* m = cellOf(l, "g/m1,2");
        CHECK(hc && hc->isKey && hc->text == "0");
        CHECK(hr && hr->isKey && hr->text == "1");
        CHECK(m && m->text == "5");
        checkClean(l);
    }
    {
        // A non-ref row slot renders as "-", not a crash.
        TObject g;
        g.id = "g";
        g.elements.push_back({"0", "", iv(7)});
        g.elements.push_back({"1", "", iv(8)});
        const Layout l = layoutGraphMatrix(stepOf({g}), g);
        const Cell* m = cellOf(l, "g/m0,1");
        CHECK(m && m->text == "-");
        checkClean(l);
    }

    // --- hash buckets -----------------------------------------------------------
    {
        TObject bk;
        bk.id = "bk";
        TObject h0, h2;
        h0.id = "h0";
        h2.id = "h2";
        h0.elements.push_back({"key", "", TValue::scalar(vk::String, "a")});
        h0.elements.push_back({"value", "", iv(1)});
        h0.elements.push_back({"next", "", TValue::ref("h2", "ptr")});
        h2.elements.push_back({"key", "", TValue::scalar(vk::String, "b")});
        h2.elements.push_back({"value", "", iv(2)});
        h2.elements.push_back({"next", "", TValue(vk::None, "null")});
        bk.elements.push_back({"0", "", TValue::ref("h0", "ptr")});
        bk.elements.push_back({"1", "", iv(9)});                       // scalar slot
        bk.elements.push_back({"2", "", TValue(vk::None, "null")});    // empty slot
        const TStep s = stepOf({bk, h0, h2});
        const Layout l = layoutHashBuckets(s, bk);
        const Cell* b0 = cellOf(l, "bk/b0");
        CHECK(b0 && b0->isKey && b0->caption == "bucket");
        const Cell* e0 = cellOf(l, "bk/b0/0");
        const Cell* e1 = cellOf(l, "bk/b0/1");
        CHECK(e0 && e0->text == "a : 1");
        CHECK(e1 && e1->text == "b : 2");
        CHECK(cellOf(l, "bk/b1/0") && cellOf(l, "bk/b1/0")->text == "9");
        CHECK(cellOf(l, "bk/b2/0") == nullptr);
        CHECK_EQ(l.edges.size(), 3u);  // bucket->a->b plus bucket->9
        checkClean(l);
    }

    // --- circular queue -----------------------------------------------------------
    {
        const TObject o = arrayObj("o1", 6, ck::CircularQueue);
        const Layout l = layoutCircularQueue(o);
        CHECK_EQ(l.cells.size(), 6u);
        const Cell* slot0 = cellOf(l, "o1/0");
        CHECK(slot0);
        for (const auto& c : l.cells)
            if (slot0) CHECK(c.pos.y >= slot0->pos.y - 1e-9);  // slot 0 at the top
        checkClean(l);
        CHECK(sameLayout(l, layoutCircularQueue(o)));
    }

    // --- dispatch -------------------------------------------------------------------
    {
        TObject empty;
        empty.id = "e1";
        const Layout l = layoutObject(empty);
        CHECK_EQ(l.cells.size(), 1u);
        CHECK(l.cells[0].text == "（空）");
    }
    {
        const TObject o = arrayObj("o1", 3, ck::Stack);
        CHECK(sameLayout(layoutObject(o), layoutStack(o)));
    }
    {
        const TStep s = chainStep();
        const auto gs = infer::groupStep(s);
        CHECK(sameLayout(layoutGroup(s, gs[0]), layoutLinkedList(s, gs[0])));
        infer::Group missing;
        missing.rootId = "nope";
        missing.kind = ck::Tree;
        CHECK(layoutGroup(s, missing).cells.empty());
    }
}