// Presentation-only visibility: inference still sees the complete trace, while
// standalone GDB scalar pointee wrappers stay out of the structure canvas.
(function (global) {
"use strict";
const DS = global.DS;
const { ck, vk, isRef, targetId } = DS;

const SCALARS = new Set([vk.Int, vk.Float, vk.Bool, vk.String, vk.None]);

function referencedObjectIds(step) {
    const referenced = new Set();
    for (const obj of step.objects) {
        for (const element of obj.elements) {
            if (!isRef(element.value)) continue;
            const id = targetId(element.value);
            if (id && id !== obj.id) referenced.add(id);
        }
        for (const edge of obj.edges) {
            const from = edge.fromId || obj.id;
            if (edge.toId && from !== edge.toId) referenced.add(edge.toId);
        }
    }
    return referenced;
}

function isStandaloneScalarWrapper(step, group, referenced) {
    if (group.kind !== ck.Object || group.members.length !== 1) return false;
    const obj = DS.findObject(step, group.rootId);
    if (!obj || obj.id !== group.rootId || !/\*\s*$/.test(obj.typeName)) return false;
    if (obj.kindHint || obj.truncated || obj.edges.length !== 0 || obj.elements.length !== 1)
        return false;
    const element = obj.elements[0];
    return element.key === "*" && SCALARS.has(element.value.kind) && !referenced.has(obj.id);
}

function projectStep(step, overrides = {}) {
    const visibleGroups = [];
    const hiddenRootIds = [];
    const visibleObjectIds = [];
    const visible = new Set();
    const referenced = referencedObjectIds(step);
    for (const group of DS.infer.groupStep(step, overrides)) {
        if (isStandaloneScalarWrapper(step, group, referenced)) {
            hiddenRootIds.push(group.rootId);
            continue;
        }
        visibleGroups.push(group);
        for (const id of group.members) {
            if (visible.has(id)) continue;
            visible.add(id);
            visibleObjectIds.push(id);
        }
    }
    return { visibleGroups, hiddenRootIds, visibleObjectIds, hasVisibleScene: visibleGroups.length > 0 };
}

DS.sceneProjection = { projectStep };
})(typeof globalThis !== "undefined" ? globalThis : this);
