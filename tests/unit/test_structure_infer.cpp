#include "structure_infer.h"
#include "test_harness.h"

namespace {

TValue iv(int n) { return TValue::scalar(vk::Int, std::to_string(n)); }
TValue sv(const std::string& s) { return TValue::scalar(vk::String, s); }

TObject makeObj(const std::string& id, const std::string& type)
{
    TObject o;
    o.id = id;
    o.typeName = type;
    return o;
}

void put(TObject& o, const std::string& key, TValue v)
{
    o.elements.push_back({key, "", std::move(v)});
}

TStep stepOf(std::vector<TObject> objects)
{
    TStep s;
    s.objects = std::move(objects);
    return s;
}

const infer::Group* groupOf(const std::vector<infer::Group>& gs, const std::string& root)
{
    for (const auto& g : gs)
        if (g.rootId == root) return &g;
    return nullptr;
}

// Three-node chain n1 -> n2 -> n3, payload field "val".
TStep chainStep(bool doubly = false)
{
    TObject n1 = makeObj("n1", "Node");
    TObject n2 = makeObj("n2", "Node");
    TObject n3 = makeObj("n3", "Node");
    put(n1, "val", iv(1));
    put(n2, "val", iv(2));
    put(n3, "val", iv(3));
    put(n1, "next", TValue::ref("n2", "ptr"));
    put(n2, "next", TValue::ref("n3", "ptr"));
    put(n3, "next", TValue(vk::None, "null"));
    if (doubly) {
        put(n1, "prev", TValue(vk::None, "null"));
        put(n2, "prev", TValue::ref("n1", "ptr"));
        put(n3, "prev", TValue::ref("n2", "ptr"));
    }
    return stepOf({n1, n2, n3});
}

// Root r with children a, b; a has left child c.
TStep treeStep()
{
    TObject r = makeObj("r", "TNode");
    TObject a = makeObj("a", "TNode");
    TObject b = makeObj("b", "TNode");
    TObject c = makeObj("c", "TNode");
    for (TObject* o : {&r, &a, &b, &c}) {
        put(*o, "val", iv(0));
        put(*o, "left", TValue(vk::None, "null"));
        put(*o, "right", TValue(vk::None, "null"));
    }
    r.elements[1].value = TValue::ref("a", "ptr");
    r.elements[2].value = TValue::ref("b", "ptr");
    a.elements[1].value = TValue::ref("c", "ptr");
    return stepOf({r, a, b, c});
}

// 3x3 numeric matrix: g holds refs to three numeric rows.
TStep matrixStep()
{
    TObject g = makeObj("g", "Grid");
    g.kindHint = ck::Array;
    std::vector<TObject> rows;
    for (int i = 0; i < 3; ++i) {
        TObject row = makeObj("r" + std::to_string(i), "Row");
        for (int j = 0; j < 3; ++j) put(row, std::to_string(j), iv(i * 3 + j));
        put(g, std::to_string(i), TValue::ref(row.id, "row"));
        rows.push_back(row);
    }
    std::vector<TObject> objs{g};
    objs.insert(objs.end(), rows.begin(), rows.end());
    return stepOf(objs);
}

// Bucket array whose slots head user chains: h0 -> h2, h1 alone.
TStep chainedStep()
{
    TObject buckets = makeObj("bk", "Buckets");
    buckets.kindHint = ck::Array;
    TObject h0 = makeObj("h0", "Entry");
    TObject h2 = makeObj("h2", "Entry");
    TObject h1 = makeObj("h1", "Entry");
    put(h0, "key", sv("a"));
    put(h0, "value", iv(1));
    put(h0, "next", TValue::ref("h2", "ptr"));
    put(h2, "key", sv("b"));
    put(h2, "value", iv(2));
    put(h2, "next", TValue(vk::None, "null"));
    put(h1, "key", sv("c"));
    put(h1, "value", iv(3));
    put(h1, "next", TValue(vk::None, "null"));
    put(buckets, "0", TValue::ref("h0", "ptr"));
    put(buckets, "1", TValue::ref("h1", "ptr"));
    return stepOf({buckets, h0, h2, h1});
}

// dict of vertex -> neighbour-name list: A->[B], B->[C], C->[].
TStep adjlistStep()
{
    TObject g = makeObj("g", "dict");
    TObject ra = makeObj("ra", "list");
    TObject rb = makeObj("rb", "list");
    TObject rc = makeObj("rc", "list");
    put(ra, "0", sv("B"));
    put(rb, "0", sv("C"));
    put(g, "A", TValue::ref("ra", "list"));
    put(g, "B", TValue::ref("rb", "list"));
    put(g, "C", TValue::ref("rc", "list"));
    return stepOf({g, ra, rb, rc});
}

}  // namespace

void testStructureInfer()
{
    // --- type layer --------------------------------------------------------
    const std::pair<const char*, const char*> types[] = {
        {"std::vector<int>", ck::Array},
        {"std::array<int, 3>", ck::Array},
        {"std::stack<int>", ck::Stack},
        {"std::queue<int>", ck::Queue},
        {"std::deque<int>", ck::Deque},
        {"std::priority_queue<int>", ck::Heap},
        {"std::unordered_map<std::string, int>", ck::HashMap},
        {"std::map<std::string, int>", ck::Map},
        {"std::set<int>", ck::Set},
        {"std::unordered_set<int>", ck::Set},
        {"std::forward_list<int>", ck::LinkedList},
        {"std::list<int>", ck::LinkedList},
        {"dict", ck::HashMap},
        {"list", ck::List},
        {"tuple", ck::Array},
        {"set", ck::Set},
        {"frozenset", ck::Set},
    };
    for (const auto& t : types) {
        TObject o = makeObj("o1", t.first);
        put(o, "0", iv(1));
        const auto gs = infer::groupStep(stepOf({o}));
        CHECK_EQ(gs.size(), 1u);
        if (gs.size() == 1) {
            CHECK_EQ(gs[0].kind, std::string(t.second));
            CHECK_NEAR(gs[0].confidence, 1.0, 1e-9);
        }
    }

    // kindHint wins over typeName.
    {
        TObject o = makeObj("o1", "std::vector<int>");
        o.kindHint = ck::Stack;
        put(o, "0", iv(1));
        const auto gs = infer::groupStep(stepOf({o}));
        CHECK_EQ(gs[0].kind, std::string(ck::Stack));
    }

    // Unknown type falls back to a plain object, never to nothing.
    {
        TObject o = makeObj("o1", "Widget");
        put(o, "x", iv(1));
        const auto gs = infer::groupStep(stepOf({o}));
        CHECK_EQ(gs[0].kind, std::string(ck::Object));
        CHECK_NEAR(gs[0].confidence, 1.0, 1e-9);
    }

    // --- pointer chains ----------------------------------------------------
    {
        const auto gs = infer::groupStep(chainStep());
        CHECK_EQ(gs.size(), 1u);
        const infer::Group* g = groupOf(gs, "n1");
        CHECK(g != nullptr);
        if (g) {
            CHECK_EQ(g->kind, std::string(ck::LinkedList));
            CHECK_EQ(g->members, (std::vector<std::string>{"n1", "n2", "n3"}));
            CHECK_NEAR(g->confidence, 0.9, 1e-9);
            CHECK(contains(g->explanation, "3 节点链"));
        }
    }
    {
        const auto gs = infer::groupStep(chainStep(true));
        const infer::Group* g = groupOf(gs, "n1");
        CHECK(g && contains(g->explanation, "双向"));
    }
    {
        TObject n1 = makeObj("n1", "Node");
        put(n1, "val", iv(1));
        put(n1, "next", TValue(vk::None, "null"));
        const auto gs = infer::groupStep(stepOf({n1}));
        const infer::Group* g = groupOf(gs, "n1");
        CHECK(g && g->kind == ck::LinkedList);
        CHECK(g && std::abs(g->confidence - 0.5) < 1e-9);
        CHECK(g && has(g->alternatives, ck::Object));
    }
    {
        // Lasso: head n1 feeds the cycle n2 <-> n3. A pure cycle where every
        // node is a next-target has no head and falls through to plain objects.
        TObject n1 = makeObj("n1", "Node");
        TObject n2 = makeObj("n2", "Node");
        TObject n3 = makeObj("n3", "Node");
        put(n1, "next", TValue::ref("n2", "ptr"));
        put(n2, "next", TValue::ref("n3", "ptr"));
        put(n3, "next", TValue::ref("n2", "ptr"));
        const auto gs = infer::groupStep(stepOf({n1, n2, n3}));
        CHECK_EQ(gs.size(), 1u);
        const infer::Group* g = groupOf(gs, "n1");
        CHECK(g && std::abs(g->confidence - 0.6) < 1e-9);
        CHECK(g && contains(g->explanation, "循环"));
    }

    // --- trees -------------------------------------------------------------
    {
        const auto gs = infer::groupStep(treeStep());
        CHECK_EQ(gs.size(), 1u);
        const infer::Group* g = groupOf(gs, "r");
        CHECK(g != nullptr);
        if (g) {
            CHECK_EQ(g->kind, std::string(ck::Tree));
            CHECK_EQ(g->members, (std::vector<std::string>{"r", "a", "c", "b"}));
            CHECK_NEAR(g->confidence, 0.9, 1e-9);
        }
    }
    {
        TObject r = makeObj("r", "TNode");
        put(r, "left", TValue(vk::None, "null"));
        put(r, "right", TValue(vk::None, "null"));
        const auto gs = infer::groupStep(stepOf({r}));
        const infer::Group* g = groupOf(gs, "r");
        CHECK(g && std::abs(g->confidence - 0.5) < 1e-9);
        CHECK(g && has(g->alternatives, ck::LinkedList));
    }

    // --- containers of containers ------------------------------------------
    {
        const auto gs = infer::groupStep(matrixStep());
        const infer::Group* g = groupOf(gs, "g");
        CHECK(g != nullptr);
        if (g) {
            CHECK_EQ(g->kind, std::string(ck::Graph));
            CHECK_EQ(g->variant, std::string("matrix"));
            CHECK_NEAR(g->confidence, 0.6, 1e-9);
            CHECK_EQ(g->members.size(), 4u);
        }
        CHECK(groupOf(gs, "r0") == nullptr);  // rows absorbed, not separate groups
    }
    {
        const auto gs = infer::groupStep(chainedStep());
        const infer::Group* g = groupOf(gs, "bk");
        CHECK(g != nullptr);
        if (g) {
            CHECK_EQ(g->kind, std::string(ck::HashMap));
            CHECK_EQ(g->variant, std::string("chained"));
            CHECK_NEAR(g->confidence, 0.6, 1e-9);
            CHECK(has(g->members, "h2"));  // chain walked past the bucket head
        }
        CHECK(groupOf(gs, "h0") == nullptr);
    }
    {
        const auto gs = infer::groupStep(adjlistStep());
        const infer::Group* g = groupOf(gs, "g");
        CHECK(g != nullptr);
        if (g) {
            CHECK_EQ(g->kind, std::string(ck::Graph));
            CHECK_EQ(g->variant, std::string("adjlist"));
            CHECK_NEAR(g->confidence, 0.5, 1e-9);
        }
    }
    {
        // Ragged rows of non-numbers read as hash buckets.
        TObject g = makeObj("g", "Buckets");
        g.kindHint = ck::Array;
        TObject r0 = makeObj("r0", "Row");
        TObject r1 = makeObj("r1", "Row");
        put(r0, "0", sv("x"));
        put(r0, "1", sv("y"));
        put(r1, "0", sv("z"));
        put(g, "0", TValue::ref("r0", "row"));
        put(g, "1", TValue::ref("r1", "row"));
        const auto gs = infer::groupStep(stepOf({g, r0, r1}));
        const infer::Group* grp = groupOf(gs, "g");
        CHECK(grp && grp->kind == ck::HashMap);
        CHECK(grp && std::abs(grp->confidence - 0.5) < 1e-9);
    }

    // --- overrides ----------------------------------------------------------
    {
        // Container kind on a chain: root keeps only itself, nodes released.
        const infer::Overrides ov{{"n1", ck::Array}};
        const auto gs = infer::groupStep(chainStep(), ov);
        const infer::Group* g = groupOf(gs, "n1");
        CHECK(g && g->kind == ck::Array);
        CHECK(g && g->members.size() == 1);
        CHECK(g && contains(g->explanation, "用户手动指定"));
        CHECK(groupOf(gs, "n2") != nullptr);
        CHECK(groupOf(gs, "n3") != nullptr);
        CHECK_EQ(gs.size(), 3u);
    }
    {
        // Graph override absorbs the rows so they are not drawn twice.
        const infer::Overrides ov{{"g", ck::Graph}};
        const auto gs = infer::groupStep(matrixStep(), ov);
        const infer::Group* g = groupOf(gs, "g");
        CHECK(g && g->kind == ck::Graph);
        CHECK(g && g->members.size() == 4);
        CHECK(groupOf(gs, "r0") == nullptr);
    }

    // --- role annotation -----------------------------------------------------
    {
        TObject o = makeObj("o1", "std::stack<int>");
        put(o, "0", iv(1));
        put(o, "1", iv(2));
        put(o, "2", iv(3));
        TStep s = stepOf({o});
        infer::annotateStep(s);
        CHECK_EQ(s.objects[0].elements[2].role, std::string(role::Top));
        CHECK(s.objects[0].elements[0].role.empty());
    }
    {
        TObject o = makeObj("o1", "std::queue<int>");
        put(o, "0", iv(1));
        put(o, "1", iv(2));
        TStep s = stepOf({o});
        infer::annotateStep(s);
        CHECK_EQ(s.objects[0].elements[0].role, std::string(role::Front));
        CHECK_EQ(s.objects[0].elements[1].role, std::string(role::Rear));

        TObject one = makeObj("o2", "std::queue<int>");
        put(one, "0", iv(9));
        TStep s2 = stepOf({one});
        infer::annotateStep(s2);
        CHECK_EQ(s2.objects[0].elements[0].role, std::string(role::Front));
    }
    {
        TObject o = makeObj("o1", "Ring");
        o.kindHint = ck::CircularQueue;
        for (int i = 0; i < 5; ++i) put(o, std::to_string(i), iv(i));
        TStep s = stepOf({o});
        TFrame f;
        f.frameId = "f0";
        f.locals.push_back({"head", "int", iv(1)});
        f.locals.push_back({"tail", "int", iv(3)});
        s.frames.push_back(f);
        infer::annotateStep(s);
        CHECK_EQ(s.objects[0].elements[1].role, std::string(role::Front));
        CHECK_EQ(s.objects[0].elements[3].role, std::string(role::Rear));
    }
    {
        // A 20-digit cursor must not overflow std::stoi (out_of_range regression);
        // it is skipped, while the valid tail cursor still gets its marker.
        TObject o = makeObj("o1", "Ring");
        o.kindHint = ck::CircularQueue;
        for (int i = 0; i < 4; ++i) put(o, std::to_string(i), iv(i));
        TStep s = stepOf({o});
        TFrame f;
        f.frameId = "f0";
        f.locals.push_back({"head", "int", TValue::scalar(vk::Int, "99999999999999999999")});
        f.locals.push_back({"tail", "int", iv(2)});
        s.frames.push_back(f);
        infer::annotateStep(s);
        CHECK(s.objects[0].elements[0].role.empty());
        CHECK(s.objects[0].elements[1].role.empty());
        CHECK_EQ(s.objects[0].elements[2].role, std::string(role::Rear));
    }
    {
        TStep s = adjlistStep();
        TFrame f;
        f.frameId = "f0";
        f.locals.push_back({"u", "str", sv("B")});
        s.frames.push_back(f);
        infer::annotateStep(s);
        const TObject* g = s.findObject("g");
        CHECK(g && g->find("B") && g->find("B")->role == role::Current);
    }
    {
        // Single-container list gets head/tail; a multi-node chain does not.
        TObject o = makeObj("o1", "list");
        put(o, "0", iv(1));
        put(o, "1", iv(2));
        TStep s = stepOf({o});
        infer::annotateStep(s);
        CHECK_EQ(s.objects[0].elements[0].role, std::string(role::Head));
        CHECK_EQ(s.objects[0].elements[1].role, std::string(role::Tail));
    }
    {
        // annotateStep is idempotent, and a re-judgement clears stale markers.
        TObject o = makeObj("o1", "std::stack<int>");
        put(o, "0", iv(1));
        put(o, "1", iv(2));
        TStep s = stepOf({o});
        infer::annotateStep(s);
        infer::annotateStep(s);
        CHECK_EQ(s.objects[0].elements[1].role, std::string(role::Top));
        infer::annotateStep(s, {{"o1", ck::Object}});
        CHECK(s.objects[0].elements[1].role.empty());
    }

    // --- ordering ------------------------------------------------------------
    {
        TObject plain = makeObj("x1", "Widget");
        put(plain, "a", iv(1));
        TStep s = chainStep();
        s.objects.insert(s.objects.begin(), plain);
        const auto gs = infer::groupStep(s);
        CHECK_EQ(gs.size(), 2u);
        if (gs.size() == 2) {
            CHECK_EQ(gs[0].rootId, std::string("x1"));
            CHECK_EQ(gs[1].rootId, std::string("n1"));
        }
    }

    // --- degenerate inputs ----------------------------------------------------
    {
        const TStep empty;
        CHECK(infer::groupStep(empty).empty());
        TStep mutableEmpty;
        infer::annotateStep(mutableEmpty);  // must not crash
        CHECK(mutableEmpty.objects.empty());
    }
    {
        // A next pointer to an unrecorded id degrades to a one-node chain.
        TObject n1 = makeObj("n1", "Node");
        put(n1, "val", iv(1));
        put(n1, "next", TValue::ref("ghost", "ptr"));
        const auto gs = infer::groupStep(stepOf({n1}));
        CHECK_EQ(gs.size(), 1u);
        const infer::Group* g = groupOf(gs, "n1");
        CHECK(g && g->kind == ck::LinkedList);
        CHECK(g && g->members.size() == 1);
        CHECK(g && std::abs(g->confidence - 0.5) < 1e-9);
    }
    {
        // A left pointer to an unrecorded id degrades to a root-only tree.
        TObject r = makeObj("r", "TNode");
        put(r, "left", TValue::ref("ghost", "ptr"));
        put(r, "right", TValue(vk::None, "null"));
        const auto gs = infer::groupStep(stepOf({r}));
        const infer::Group* g = groupOf(gs, "r");
        CHECK(g && g->kind == ck::Tree);
        CHECK(g && g->members.size() == 1);
        CHECK(g && has(g->alternatives, ck::LinkedList));
    }
    {
        // Self-loop at the tail of a chain is a cycle; a pure self-loop node has
        // no head (it is its own next-target) and falls through to a plain object.
        TObject n1 = makeObj("n1", "Node");
        TObject n2 = makeObj("n2", "Node");
        put(n1, "next", TValue::ref("n2", "ptr"));
        put(n2, "next", TValue::ref("n2", "ptr"));
        const auto gs = infer::groupStep(stepOf({n1, n2}));
        const infer::Group* g = groupOf(gs, "n1");
        CHECK(g && std::abs(g->confidence - 0.6) < 1e-9);
        CHECK(g && contains(g->explanation, "循环"));
        CHECK(g && g->members.size() == 2);

        TObject solo = makeObj("s1", "Node");
        put(solo, "next", TValue::ref("s1", "ptr"));
        const auto gs2 = infer::groupStep(stepOf({solo}));
        CHECK_EQ(gs2.size(), 1u);
        CHECK_EQ(gs2[0].kind, std::string(ck::Object));
    }
    {
        // 501-node chain is capped at 500 members; the tail becomes its own object.
        std::vector<TObject> objs;
        for (int i = 0; i <= 500; ++i) {
            TObject n = makeObj("n" + std::to_string(i), "Node");
            put(n, "val", iv(i));
            if (i < 500)
                put(n, "next", TValue::ref("n" + std::to_string(i + 1), "ptr"));
            else
                put(n, "next", TValue(vk::None, "null"));
            objs.push_back(n);
        }
        const auto gs = infer::groupStep(stepOf(objs));
        const infer::Group* g = groupOf(gs, "n0");
        CHECK(g && g->kind == ck::LinkedList);
        CHECK(g && g->members.size() == 500);
        CHECK(groupOf(gs, "n500") != nullptr);
        CHECK_EQ(gs.size(), 2u);
    }
    {
        // A left/right cycle reachable from an untargeted root stays finite.
        TObject r = makeObj("r", "TNode");
        TObject a = makeObj("a", "TNode");
        TObject b = makeObj("b", "TNode");
        put(r, "left", TValue::ref("a", "ptr"));
        put(r, "right", TValue(vk::None, "null"));
        put(a, "left", TValue::ref("b", "ptr"));
        put(a, "right", TValue(vk::None, "null"));
        put(b, "left", TValue(vk::None, "null"));
        put(b, "right", TValue::ref("a", "ptr"));
        const auto gs = infer::groupStep(stepOf({r, a, b}));
        CHECK_EQ(gs.size(), 1u);
        const infer::Group* g = groupOf(gs, "r");
        CHECK(g && g->kind == ck::Tree);
        CHECK(g && g->members == (std::vector<std::string>{"r", "a", "b"}));
        CHECK_NEAR(g->confidence, 0.9, 1e-9);
    }

    // --- override semantics ----------------------------------------------------
    {
        // A container-kind override on a chain releases the tail nodes as objects.
        const auto gs = infer::groupStep(chainStep(), {{"n1", ck::Stack}});
        CHECK_EQ(gs.size(), 3u);
        const infer::Group* g = groupOf(gs, "n1");
        CHECK(g && g->kind == ck::Stack);
        CHECK(g && g->members.size() == 1);
        CHECK(groupOf(gs, "n2") && groupOf(gs, "n2")->kind == ck::Object);
        CHECK(groupOf(gs, "n3") && groupOf(gs, "n3")->kind == ck::Object);
    }
    {
        // LinkedList/Tree overrides keep the whole membership.
        const auto gs = infer::groupStep(chainStep(), {{"n1", ck::LinkedList}});
        CHECK_EQ(gs.size(), 1u);
        CHECK_EQ(gs[0].members, (std::vector<std::string>{"n1", "n2", "n3"}));
        CHECK_NEAR(gs[0].confidence, 1.0, 1e-9);
        CHECK(contains(gs[0].explanation, "用户手动指定"));

        const auto gt = infer::groupStep(treeStep(), {{"r", ck::Tree}});
        CHECK_EQ(gt.size(), 1u);
        CHECK_EQ(gt[0].members, (std::vector<std::string>{"r", "a", "c", "b"}));
    }
    {
        // An unknown override kind is ignored, leaving the inferred judgement.
        const auto gs = infer::groupStep(chainStep(), {{"n1", "banana"}});
        CHECK_EQ(gs.size(), 1u);
        CHECK_EQ(gs[0].kind, std::string(ck::LinkedList));
        CHECK_NEAR(gs[0].confidence, 0.9, 1e-9);
    }
    {
        // Graph override on an adjacency list absorbs the row lists.
        const auto gs = infer::groupStep(adjlistStep(), {{"g", ck::Graph}});
        const infer::Group* g = groupOf(gs, "g");
        CHECK(g && g->kind == ck::Graph);
        CHECK(g && g->variant == "adjlist");
        CHECK(g && g->members.size() == 4);
        CHECK(groupOf(gs, "ra") == nullptr);
    }
    {
        // HashMap override keeps the walked chain members.
        const auto gs = infer::groupStep(chainedStep(), {{"bk", ck::HashMap}});
        const infer::Group* g = groupOf(gs, "bk");
        CHECK(g && g->variant == "chained");
        CHECK(g && has(g->members, "h2"));
        CHECK_NEAR(g->confidence, 1.0, 1e-9);
    }
    {
        // groupStep is idempotent under a fixed override, and first-encounter
        // order survives the release/re-sort of overridden members.
        TObject plain = makeObj("x1", "Widget");
        put(plain, "a", iv(1));
        TStep s = chainStep();
        s.objects.insert(s.objects.begin(), plain);
        const infer::Overrides ov{{"n1", ck::Array}};
        const auto g1 = infer::groupStep(s, ov);
        const auto g2 = infer::groupStep(s, ov);
        CHECK_EQ(g1.size(), g2.size());
        for (size_t i = 0; i < g1.size() && i < g2.size(); ++i) {
            CHECK_EQ(g1[i].rootId, g2[i].rootId);
            CHECK_EQ(g1[i].kind, g2[i].kind);
            CHECK_EQ(g1[i].members, g2[i].members);
        }
        CHECK_EQ(g1.size(), 4u);
        if (g1.size() == 4) {
            CHECK_EQ(g1[0].rootId, std::string("x1"));
            CHECK_EQ(g1[1].rootId, std::string("n1"));
            CHECK_EQ(g1[2].rootId, std::string("n2"));
            CHECK_EQ(g1[3].rootId, std::string("n3"));
        }
    }
    {
        // annotateStep propagates the group kind to every member; a multi-node
        // chain gets no head/tail cursor (those belong to single-container lists).
        TStep s = chainStep();
        infer::annotateStep(s);
        for (const auto& o : s.objects) {
            CHECK_EQ(o.kind, std::string(ck::LinkedList));
            for (const auto& e : o.elements) CHECK(e.role.empty());
        }
    }
}