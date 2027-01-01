#ifndef SCENE_PROJECTION_H
#define SCENE_PROJECTION_H

#include <string>
#include <vector>

#include "structure_infer.h"
#include "trace_model.h"

namespace sceneproj {

struct Projection {
    std::vector<infer::Group> visibleGroups;
    std::vector<std::string> hiddenRootIds;
    std::vector<std::string> visibleObjectIds;
    bool hasVisibleScene = false;
};

Projection projectStep(const TStep& step, const infer::Overrides& overrides = {});

}  // namespace sceneproj

#endif  // SCENE_PROJECTION_H
