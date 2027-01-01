#include "scene_projection.h"
#include "test_harness.h"

namespace {

TObject scalarWrapper(const std::string& id, const std::string& valueKind = vk::Int)
{
    TObject obj;
    obj.id = id;
    obj.typeName = "int*";
    obj.elements.push_back({"*", "", TValue::scalar(valueKind, "42")});
    obj.totalSize = 1;
    return obj;
}

}  // namespace

void testSceneProjection()
{
    TStep step;
    step.objects.push_back(scalarWrapper("o1"));
    step.objects.push_back(scalarWrapper("o2", vk::Float));
    step.objects.back().typeName = "double *";

    TObject holder;
    holder.id = "o3";
    holder.typeName = "Holder";
    holder.elements.push_back({"ptr", "", TValue::ref("o2", "ptr")});
    step.objects.push_back(holder);

    TObject point;
    point.id = "o4";
    point.typeName = "Point";
    point.elements.push_back({"x", "", TValue::scalar(vk::Int, "3")});
    point.elements.push_back({"y", "", TValue::scalar(vk::Int, "4")});
    step.objects.push_back(point);

    TObject node;
    node.id = "o5";
    node.typeName = "Node";
    node.elements.push_back({"val", "", TValue::scalar(vk::Int, "7")});
    node.elements.push_back({"next", "", TValue::scalar(vk::None, "nullptr")});
    step.objects.push_back(node);

    TObject array;
    array.id = "o6";
    array.typeName = "std::vector<int>";
    array.elements.push_back({"0", "", TValue::scalar(vk::Int, "0")});
    array.elements.push_back({"1", "", TValue::scalar(vk::Int, "1")});
    step.objects.push_back(array);

    step.objects.push_back(scalarWrapper("o7", vk::Unknown));
    step.objects.push_back(scalarWrapper("o8", vk::Ref));
    step.objects.push_back(scalarWrapper("o9"));
    step.objects.back().edges.push_back({"o9", "o9", "self", ek::Ref});
    step.objects.push_back(scalarWrapper("o10"));
    step.objects.back().kindHint = ck::Array;
    step.objects.push_back(scalarWrapper("o11"));
    step.objects.back().truncated = true;
    step.objects.push_back(scalarWrapper("o12"));
    step.objects.back().typeName = "int";
    step.objects.push_back(scalarWrapper("o13"));
    step.objects.back().elements.push_back({"extra", "", TValue::scalar(vk::Int, "1")});

    step.objects.push_back(scalarWrapper("o14"));
    TObject edgeHolder;
    edgeHolder.id = "o15";
    edgeHolder.typeName = "EdgeHolder";
    edgeHolder.edges.push_back({"o15", "o14", "ptr", ek::Ref});
    step.objects.push_back(edgeHolder);

    TFrame frame;
    frame.locals.push_back({"p", "int*", TValue::ref("o1", "p")});
    step.frames.push_back(frame);

    const auto fullGroups = infer::groupStep(step);
    const auto projection = sceneproj::projectStep(step);
    CHECK_EQ(fullGroups.size(), 15u);
    CHECK_EQ(projection.hiddenRootIds, std::vector<std::string>{"o1"});
    CHECK_EQ(projection.visibleGroups.size(), 14u);
    CHECK(projection.hasVisibleScene);
    CHECK(has(projection.visibleObjectIds, "o2"));
    CHECK(has(projection.visibleObjectIds, "o4"));
    CHECK(has(projection.visibleObjectIds, "o5"));
    CHECK(has(projection.visibleObjectIds, "o6"));
    CHECK(has(projection.visibleObjectIds, "o7"));
    CHECK(has(projection.visibleObjectIds, "o8"));
    CHECK(has(projection.visibleObjectIds, "o9"));
    CHECK(has(projection.visibleObjectIds, "o10"));
    CHECK(has(projection.visibleObjectIds, "o11"));
    CHECK(has(projection.visibleObjectIds, "o12"));
    CHECK(has(projection.visibleObjectIds, "o13"));
    CHECK(has(projection.visibleObjectIds, "o14"));
    CHECK(!has(projection.visibleObjectIds, "o1"));

    TStep onlyWrapper;
    onlyWrapper.objects.push_back(scalarWrapper("o1"));
    onlyWrapper.frames.push_back(frame);
    const auto hidden = sceneproj::projectStep(onlyWrapper);
    CHECK(!hidden.hasVisibleScene);
    CHECK(hidden.visibleGroups.empty());
    CHECK_EQ(hidden.hiddenRootIds, std::vector<std::string>{"o1"});

    const auto overridden = sceneproj::projectStep(onlyWrapper, {{"o1", ck::Array}});
    CHECK(overridden.hasVisibleScene);
    CHECK_EQ(overridden.visibleGroups.size(), 1u);
    CHECK(overridden.hiddenRootIds.empty());

    const auto empty = sceneproj::projectStep(TStep{});
    CHECK(!empty.hasVisibleScene);
    CHECK(empty.hiddenRootIds.empty());
}
