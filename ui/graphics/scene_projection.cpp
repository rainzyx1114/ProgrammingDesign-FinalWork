#include "scene_projection.h"

#include <set>

namespace sceneproj {
namespace {

bool isScalar(const TValue& value)
{
    return value.kind == vk::Int || value.kind == vk::Float || value.kind == vk::Bool ||
           value.kind == vk::String || value.kind == vk::None;
}

bool isPointerType(const std::string& typeName)
{
    const size_t end = typeName.find_last_not_of(" \t\n\r\f\v");
    return end != std::string::npos && typeName[end] == '*';
}

std::set<std::string> referencedObjectIds(const TStep& step)
{
    std::set<std::string> referenced;
    for (const auto& obj : step.objects) {
        for (const auto& element : obj.elements) {
            if (!element.value.isRef()) continue;
            const std::string id = element.value.targetId();
            if (!id.empty() && id != obj.id) referenced.insert(id);
        }
        for (const auto& edge : obj.edges) {
            const std::string& from = edge.fromId.empty() ? obj.id : edge.fromId;
            if (!edge.toId.empty() && from != edge.toId) referenced.insert(edge.toId);
        }
    }
    return referenced;
}

bool isStandaloneScalarWrapper(const TStep& step, const infer::Group& group,
                               const std::set<std::string>& referenced)
{
    if (group.kind != ck::Object || group.members.size() != 1) return false;
    const TObject* obj = step.findObject(group.rootId);
    if (!obj || obj->id != group.rootId || !isPointerType(obj->typeName)) return false;
    if (!obj->kindHint.empty() || obj->truncated || !obj->edges.empty() ||
        obj->elements.size() != 1)
        return false;
    const TElement& element = obj->elements.front();
    return element.key == "*" && isScalar(element.value) && !referenced.count(obj->id);
}

}  // namespace

Projection projectStep(const TStep& step, const infer::Overrides& overrides)
{
    Projection projection;
    const std::set<std::string> referenced = referencedObjectIds(step);
    std::set<std::string> visible;
    for (const auto& group : infer::groupStep(step, overrides)) {
        if (isStandaloneScalarWrapper(step, group, referenced)) {
            projection.hiddenRootIds.push_back(group.rootId);
            continue;
        }
        projection.visibleGroups.push_back(group);
        for (const auto& id : group.members) {
            if (!visible.insert(id).second) continue;
            projection.visibleObjectIds.push_back(id);
        }
    }
    projection.hasVisibleScene = !projection.visibleGroups.empty();
    return projection;
}

}  // namespace sceneproj
