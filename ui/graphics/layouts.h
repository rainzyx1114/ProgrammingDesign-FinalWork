#ifndef DS_LAYOUTS_H
#define DS_LAYOUTS_H

// Geometry for the data-structure scene, in scene coordinates.
//
// Deliberately free of Qt GUI types: the layouts are the part worth testing, and
// ds_tests links them without a QApplication. Every layout is deterministic --
// same object, same coordinates -- so exported screenshots are reproducible.

#include <string>
#include <vector>

#include "structure_infer.h"
#include "trace_model.h"

namespace dsl {

struct Point {
    double x = 0.0;
    double y = 0.0;
};

// One drawn box: an array slot, a map key/value, a list node, a tree node.
struct Cell {
    std::string id;       // "<objectId>/<key>", stable across steps
    std::string text;     // value shown inside the box
    std::string caption;  // index / key / field name shown above the box
    std::string role;     // role::* -- drives the marker drawn beside the box
    Point pos;            // top-left corner
    double width = 0.0;
    double height = 0.0;
    bool isKey = false;   // key half of a key/value pair
    bool isRef = false;   // value is a reference, drawn as an arrow source
    bool roleRight = false;  // marker beside the box; below would hit the next cell
};

struct Edge {
    std::string fromId;
    std::string toId;
    std::string label;
    std::string kind;  // ek::*
};

struct Layout {
    std::vector<Cell> cells;
    std::vector<Edge> edges;
    double width = 0.0;
    double height = 0.0;
};

// Shared metrics so every layout lines up when stacked in one scene.
constexpr double kCellW = 66.0;
constexpr double kCellH = 40.0;
constexpr double kGapX = 8.0;
constexpr double kGapY = 10.0;
constexpr double kCaptionH = 16.0;
constexpr double kRoleH = 16.0;
constexpr double kNodeW = 110.0;
constexpr double kRoleW = 40.0;
constexpr int kMaxGraphNodes = 30;

// Grid of slots, wrapping every `perRow` cells. O(n).
Layout layoutArray(const TObject& obj, int perRow = 16);

// Key/value rows. O(n). Used for dict / std::map / std::unordered_map until the
// bucket view lands, and for sets (single column).
Layout layoutMap(const TObject& obj);

// Vertical slots, top of stack drawn last (topmost on screen). O(n).
Layout layoutStack(const TObject& obj);

// Horizontal slots, front at the left. O(n).
Layout layoutQueue(const TObject& obj);

// A heap is an array, but it reads as a complete binary tree: element i has
// children 2i+1 and 2i+2. Same tidy layout as layoutTree, keyed by index. O(n).
Layout layoutHeap(const TObject& obj);

// Circular vertex placement, edges as chords. O(V+E), deterministic so the same
// graph always produces the same picture. Capped at kMaxGraphNodes vertices.
Layout layoutGraphCircular(const TStep& step, const TObject& obj);

// Adjacency matrix as a labelled cell grid, row and column headers included. O(N^2).
Layout layoutGraphMatrix(const TStep& step, const TObject& obj);

// Bucket column with one chain per bucket, reusing the horizontal chain layout.
Layout layoutHashBuckets(const TStep& step, const TObject& obj);

// Fixed-capacity ring: slot i at angle 2*pi*i/capacity, so wrap-around is visible
// as the neighbour of the last slot. O(capacity).
Layout layoutCircularQueue(const TObject& obj);

// Picks a layout from obj.kind, falling back to obj.kindHint. Unknown kinds get
// the generic field grid rather than nothing, so no object is ever invisible.
Layout layoutObject(const TObject& obj);

// Pointer structures span several objects, so they need the whole step to
// resolve members. Cell ids are "<objectId>/node" -- one box per node carrying
// its scalar payload, with the pointer fields drawn as arrows instead.
Layout layoutLinkedList(const TStep& step, const infer::Group& group);

// Subtree-width tidy layout: each subtree owns a disjoint horizontal band and a
// parent is centred over its children. O(n) time and space with memoised widths.
// Skewed trees come out wider than the Reingold-Tilford optimum -- no contour
// threading -- which is an accepted trade-off at the 500-node cap.
Layout layoutTree(const TStep& step, const infer::Group& group);

// Dispatches on group.kind, covering both single-container and multi-object
// structures so the scene builder has one entry point.
Layout layoutGroup(const TStep& step, const infer::Group& group);

}  // namespace dsl

#endif  // DS_LAYOUTS_H