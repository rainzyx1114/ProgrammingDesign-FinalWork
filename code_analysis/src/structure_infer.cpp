#include "structure_infer.h"

#include <algorithm>
#include <set>

namespace {

using Index = std::map<std::string, const TObject*>;

constexpr size_t kMaxNodes = 500;

bool contains(const std::string& hay, const char* needle) {
    return hay.find(needle) != std::string::npos;
}

// Mirrors the tracers' hint tables so the interpreter backend, which emits no
// hints at all, gets the same classifications.
std::string kindFromType(const std::string& type) {
    if (type.empty()) return "";
    if (contains(type, "priority_queue")) return ck::Heap;
    if (contains(type, "unordered_map") || contains(type, "unordered_multimap")) return ck::HashMap;
    if (contains(type, "unordered_set")) return ck::Set;
    if (contains(type, "forward_list") || contains(type, "::list")) return ck::LinkedList;
    if (contains(type, "stack")) return ck::Stack;
    if (contains(type, "queue")) return ck::Queue;
    if (contains(type, "deque")) return ck::Deque;
    if (contains(type, "vector") || contains(type, "array")) return ck::Array;
    if (contains(type, "::map") || contains(type, "multimap")) return ck::Map;
    if (contains(type, "::set") || contains(type, "multiset")) return ck::Set;
    if (type == "dict") return ck::HashMap;
    if (type == "list") return ck::List;
    if (type == "tuple") return ck::Array;
    if (type == "set" || type == "frozenset") return ck::Set;
    return "";
}

bool knownKind(const std::string& kind) {
    static const std::set<std::string> all = {
        ck::Array, ck::List, ck::LinkedList, ck::Stack, ck::Queue, ck::Deque,
        ck::CircularQueue, ck::Tree, ck::Heap, ck::Graph, ck::HashMap, ck::Map, ck::Set,
        ck::Object};
    return all.count(kind) != 0;
}

std::string declaredKind(const TObject& obj) {
    if (knownKind(obj.kindHint)) return obj.kindHint;
    return kindFromType(obj.typeName);
}

const TElement* field(const TObject& obj, const std::string& name) {
    return obj.find(name);
}

bool hasField(const TObject& obj, const std::string& name) {
    return field(obj, name) != nullptr;
}

// Target of a pointer-valued field, or "" when the field is absent or null.
std::string link(const TObject& obj, const std::string& name) {
    const TElement* e = field(obj, name);
    if (!e || !e->value.isRef()) return "";
    return e->value.targetId();
}

Index buildIndex(const TStep& step) {
    Index index;
    for (const auto& o : step.objects) index[o.id] = &o;
    return index;
}

// Ids pointed at by a pointer field of the given name, across all objects.
std::set<std::string> targetsOf(const TStep& step, const std::string& fieldName) {
    std::set<std::string> targets;
    for (const auto& o : step.objects) {
        const std::string t = link(o, fieldName);
        if (!t.empty()) targets.insert(t);
    }
    return targets;
}

std::string countText(size_t n, const char* unit) {
    return std::to_string(n) + unit;
}

bool numeric(const TValue& v) {
    return v.kind == vk::Int || v.kind == vk::Float;
}

// Rows of a container-of-containers, or nullptr when an element is not a
// reference to another recorded object. A null slot is an empty hash bucket, so
// it is skipped rather than disqualifying the whole container.
std::vector<const TObject*> rowsOf(const TStep& step, const TObject& obj) {
    std::vector<const TObject*> rows;
    for (const auto& e : obj.elements) {
        if (e.value.kind == vk::None) continue;
        if (!e.value.isRef()) return {};
        const TObject* row = step.findObject(e.value.targetId());
        if (!row) return {};
        rows.push_back(row);
    }
    return rows;
}

bool sequential(const TObject& obj) {
    const std::string k = declaredKind(obj);
    return k == ck::Array || k == ck::List;
}

// A ring buffer keeps its cursors in sibling scalars rather than in the slot
// array, so the only evidence available is an in-range integer named like one.
int slotIndex(const TStep& step, const std::vector<const char*>& names, int n) {
    if (n <= 0) return -1;
    for (const auto& f : step.frames) {
        for (const auto& v : f.locals) {
            if (v.value.kind != vk::Int) continue;
            bool named = false;
            for (const char* name : names) named = named || v.name == name;
            if (!named) continue;
            const std::string& d = v.value.display;
            // >9 digits would overflow stoi, and can never be < n (n <= 100).
            if (d.empty() || d.size() > 9 ||
                d.find_first_not_of("0123456789") != std::string::npos)
                continue;
            const int i = std::stoi(d);
            if (i < n) return i;
        }
    }
    return -1;
}

// The vertex being visited is named by a scalar local, not by the graph itself.
std::string focusKey(const TStep& step, const TObject& obj) {
    for (const auto& f : step.frames) {
        for (const auto& v : f.locals) {
            if (v.name != "current" && v.name != "cur" && v.name != "u" && v.name != "node")
                continue;
            for (const auto& e : obj.elements)
                if (e.key == v.value.display) return e.key;
        }
    }
    return "";
}

}  // namespace

namespace infer {

std::vector<Group> groupStep(const TStep& step, const Overrides& overrides) {
    const Index index = buildIndex(step);
    const std::set<std::string> nextTargets = targetsOf(step, "next");
    std::set<std::string> treeTargets = targetsOf(step, "left");
    for (const auto& t : targetsOf(step, "right")) treeTargets.insert(t);

    std::set<std::string> claimed;
    std::vector<Group> groups;

    // --- shape layer: containers of containers ---------------------------
    // Runs before the chain layer so a bucket array can absorb its chains
    // instead of leaving them as separate, disconnected list drawings.
    for (const auto& obj : step.objects) {
        if (claimed.count(obj.id)) continue;
        const std::string own = declaredKind(obj);
        if (!sequential(obj) && own != ck::HashMap) continue;
        const std::vector<const TObject*> rows = rowsOf(step, obj);
        if (rows.size() < 2) continue;

        Group g;
        g.rootId = obj.id;
        g.members = {obj.id};
        const size_t n = rows.size();

        bool square = true;
        bool allNumeric = true;
        size_t firstSize = rows.front()->elements.size();
        bool ragged = false;
        for (const TObject* r : rows) {
            if (r->elements.size() != n) square = false;
            if (r->elements.size() != firstSize) ragged = true;
            for (const auto& e : r->elements)
                if (!numeric(e.value)) allNumeric = false;
        }

        bool hasChains = false;
        for (const TObject* r : rows)
            if (hasField(*r, "next")) hasChains = true;

        std::set<std::string> keys;
        for (const auto& e : obj.elements) keys.insert(e.key);
        bool adjacency = true;
        bool anyEdge = false;
        for (const TObject* r : rows) {
            for (const auto& e : r->elements) {
                if (e.value.isRef() || !keys.count(e.value.display)) adjacency = false;
                else anyEdge = true;
            }
        }

        if (square && allNumeric) {
            g.kind = ck::Graph;
            g.variant = "matrix";
            g.confidence = 0.6;
            g.explanation = std::to_string(n) + "×" + std::to_string(n) +
                            " 数值方阵，按邻接矩阵解读";
            g.alternatives = {ck::Array};
        } else if (hasChains) {
            g.kind = ck::HashMap;
            g.variant = "chained";
            g.confidence = 0.6;
            g.explanation = "数组的每个槽位指向一条链，按拉链法哈希表解读";
            g.alternatives = {ck::Array};
        } else if (adjacency && anyEdge) {
            g.kind = ck::Graph;
            g.variant = "adjlist";
            g.confidence = 0.5;
            g.explanation = "每个值都是指向本容器其它键的列表，按邻接表解读";
            g.alternatives = {own.empty() ? ck::Array : own};
        } else if (ragged && !allNumeric) {
            // Uneven rows of non-numbers read as buckets; an even grid of
            // numbers is a matrix and any other even grid is a 2-D array.
            g.kind = ck::HashMap;
            g.variant = "chained";
            g.confidence = 0.5;
            g.explanation = "各槽位是长度不等的元素列表，按哈希桶解读";
            g.alternatives = {ck::Array};
        } else {
            continue;
        }

        claimed.insert(obj.id);
        for (const TObject* r : rows) {
            claimed.insert(r->id);
            g.members.push_back(r->id);
            if (!hasChains) continue;
            std::string cur = r->id;
            std::set<std::string> seen;
            while (!cur.empty() && index.count(cur) && !seen.count(cur) && seen.size() < kMaxNodes) {
                seen.insert(cur);
                claimed.insert(cur);
                if (cur != r->id) g.members.push_back(cur);
                cur = link(*index.at(cur), "next");
            }
        }
        groups.push_back(g);
    }

    // --- shape layer: pointer chains ------------------------------------
    for (const auto& obj : step.objects) {
        if (!declaredKind(obj).empty() || claimed.count(obj.id)) continue;
        if (!hasField(obj, "next") || nextTargets.count(obj.id)) continue;

        Group g;
        g.rootId = obj.id;
        g.kind = ck::LinkedList;
        std::string cur = obj.id;
        std::set<std::string> seen;
        bool cyclic = false;
        while (!cur.empty() && index.count(cur) && seen.size() < kMaxNodes) {
            if (seen.count(cur)) {
                cyclic = true;
                break;
            }
            seen.insert(cur);
            g.members.push_back(cur);
            cur = link(*index.at(cur), "next");
        }
        for (const auto& id : g.members) claimed.insert(id);

        const bool doubly = hasField(obj, "prev");
        if (cyclic) {
            g.confidence = 0.6;
            g.explanation = "节点含 next 指针，从 " + obj.typeName + " 出发走回自身，形成 " +
                            countText(g.members.size(), " 节点循环链表");
            g.alternatives = {ck::Object};
        } else if (g.members.size() >= 2) {
            g.confidence = 0.9;
            g.explanation = "节点含 next 指针，形成 " + countText(g.members.size(), " 节点链") +
                            (doubly ? "，另有 prev 指针（双向）" : "");
        } else {
            g.confidence = 0.5;
            g.explanation = "节点含 next 指针但当前只有 1 个节点，也可能是普通结构体";
            g.alternatives = {ck::Object};
        }
        groups.push_back(g);
    }

    // --- shape layer: trees ---------------------------------------------
    for (const auto& obj : step.objects) {
        if (!declaredKind(obj).empty() || claimed.count(obj.id)) continue;
        if ((!hasField(obj, "left") && !hasField(obj, "right")) || treeTargets.count(obj.id)) continue;

        Group g;
        g.rootId = obj.id;
        g.kind = ck::Tree;
        std::set<std::string> seen;
        std::vector<std::string> stack{obj.id};
        while (!stack.empty() && seen.size() < kMaxNodes) {
            const std::string cur = stack.back();
            stack.pop_back();
            if (cur.empty() || !index.count(cur) || seen.count(cur)) continue;
            seen.insert(cur);
            g.members.push_back(cur);
            const TObject* node = index.at(cur);
            // Right first so the pre-order comes out left-to-right.
            const std::string r = link(*node, "right");
            const std::string l = link(*node, "left");
            if (!r.empty()) stack.push_back(r);
            if (!l.empty()) stack.push_back(l);
        }
        for (const auto& id : g.members) claimed.insert(id);

        if (g.members.size() >= 2) {
            g.confidence = 0.9;
            g.explanation = "节点含 left/right 指针，从根可达 " + countText(g.members.size(), " 个节点");
        } else {
            g.confidence = 0.5;
            g.explanation = "节点含 left/right 指针但只有根节点，也可能退化为链表";
            g.alternatives = {ck::LinkedList, ck::Object};
        }
        groups.push_back(g);
    }

    // --- type layer, plus anything the shape layer left over -------------
    for (const auto& obj : step.objects) {
        if (claimed.count(obj.id)) continue;
        Group g;
        g.rootId = obj.id;
        g.members = {obj.id};
        g.kind = declaredKind(obj);
        if (!g.kind.empty()) {
            g.confidence = 1.0;
            g.explanation = "类型 " + obj.typeName + " 直接对应该结构";
            if (obj.truncated) {
                g.explanation += "（元素过多，仅显示前 " + std::to_string(obj.elements.size()) + " 个）";
            }
        } else {
            g.kind = ck::Object;
            g.confidence = 1.0;
            g.explanation = "普通对象，按字段展示";
        }
        claimed.insert(obj.id);
        groups.push_back(g);
    }

    std::vector<Group> released;
    std::set<std::string> absorbed;
    for (auto& g : groups) {
        auto it = overrides.find(g.rootId);
        if (it == overrides.end() || !knownKind(it->second)) continue;
        const std::string kind = it->second;
        if (kind == ck::Graph || kind == ck::HashMap) {
            // These layouts draw the rows themselves, so the rows must stop
            // being separate structures or every row appears twice.
            auto root = index.find(g.rootId);
            if (root != index.end()) {
                for (const TObject* r : rowsOf(step, *root->second)) {
                    if (r->id == g.rootId) continue;
                    absorbed.insert(r->id);
                    // The shape layer may already have absorbed these rows.
                    if (std::find(g.members.begin(), g.members.end(), r->id) == g.members.end())
                        g.members.push_back(r->id);
                }
            }
        } else if (g.members.size() > 1 && kind != ck::LinkedList && kind != ck::Tree) {
            // A container kind draws only the root's own elements, so the rest
            // of a pointer structure would vanish. Give each node its own box.
            for (size_t i = 1; i < g.members.size(); ++i) {
                Group solo;
                solo.rootId = g.members[i];
                solo.members = {g.members[i]};
                solo.kind = ck::Object;
                solo.confidence = 1.0;
                solo.explanation = "普通对象，按字段展示";
                released.push_back(solo);
            }
            g.members.resize(1);
        }
        g.kind = kind;
        g.variant = kind == ck::Graph ? "adjlist" : (kind == ck::HashMap ? "chained" : "");
        g.confidence = 1.0;
        g.alternatives.clear();
        g.explanation = "用户手动指定为该结构";
    }
    if (!absorbed.empty()) {
        groups.erase(std::remove_if(groups.begin(), groups.end(),
                                    [&](const Group& g) {
                                        return absorbed.count(g.rootId) &&
                                               overrides.find(g.rootId) == overrides.end();
                                    }),
                     groups.end());
    }
    groups.insert(groups.end(), released.begin(), released.end());

    // Restore first-encounter order: the shape layer emits roots before the
    // containers that may precede them in the object list.
    std::map<std::string, size_t> order;
    for (size_t i = 0; i < step.objects.size(); ++i) order[step.objects[i].id] = i;
    std::stable_sort(groups.begin(), groups.end(), [&](const Group& a, const Group& b) {
        return order[a.rootId] < order[b.rootId];
    });
    return groups;
}

void annotateStep(TStep& step, const Overrides& overrides) {
    const std::vector<Group> groups = groupStep(step, overrides);
    std::map<std::string, const Group*> owner;
    for (const auto& g : groups)
        for (const auto& id : g.members) owner[id] = &g;

    for (auto& obj : step.objects) {
        auto it = owner.find(obj.id);
        if (it == owner.end()) continue;
        const Group& g = *it->second;
        obj.kind = g.kind;
        obj.confidence = g.confidence;
        obj.alternatives = g.alternatives;
        obj.explanation = g.explanation;

        // This pass owns the cursor markers, and it runs again on every 改判, so
        // last pass's markers must go before the new kind's are placed.
        for (auto& e : obj.elements)
            if (e.role == role::Head || e.role == role::Tail || e.role == role::Top ||
                e.role == role::Front || e.role == role::Rear || e.role == role::Current)
                e.role.clear();

        if (g.kind == ck::Stack && !obj.elements.empty()) {
            obj.elements.back().role = role::Top;
        } else if (g.kind == ck::CircularQueue) {
            const int n = static_cast<int>(obj.elements.size());
            const int front = slotIndex(step, {"head", "front", "start", "first"}, n);
            const int rear = slotIndex(step, {"tail", "rear", "end", "last"}, n);
            if (front >= 0) obj.elements[static_cast<size_t>(front)].role = role::Front;
            if (rear >= 0 && rear != front) obj.elements[static_cast<size_t>(rear)].role = role::Rear;
        } else if (g.kind == ck::Graph && g.variant != "matrix") {
            const std::string key = focusKey(step, obj);
            if (!key.empty())
                for (auto& e : obj.elements)
                    if (e.key == key) e.role = role::Current;
        } else if ((g.kind == ck::Queue || g.kind == ck::Deque) && !obj.elements.empty()) {
            obj.elements.front().role = role::Front;
            // One element is both ends; a single marker reads better than two.
            if (obj.elements.size() > 1) obj.elements.back().role = role::Rear;
        } else if ((g.kind == ck::LinkedList || g.kind == ck::List) && !obj.elements.empty() &&
                   g.members.size() == 1) {
            obj.elements.front().role = role::Head;
            obj.elements.back().role = role::Tail;
        }
    }
}

void annotateTrace(TTrace& trace) {
    for (auto& step : trace.steps) annotateStep(step);
}

}  // namespace infer