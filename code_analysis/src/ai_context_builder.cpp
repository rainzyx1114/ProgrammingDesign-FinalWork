#include "ai_context_builder.h"

#include <algorithm>
#include <sstream>

namespace ai_context {

namespace {

constexpr size_t kSourceBudget = 6000;
constexpr size_t kFullStepBudget = 2200;
constexpr size_t kNeighbourBudget = 220;
constexpr size_t kStructureBudget = 700;
constexpr size_t kStdoutBudget = 500;
constexpr size_t kDiagnosticBudget = 500;
constexpr size_t kEntryBudget = 1200;

// UTF-8 continuation bytes are 10xxxxxx; back up so a cut never lands inside a
// multi-byte character — nlohmann's strict serializer throws on invalid UTF-8.
size_t utf8Floor(const std::string& s, size_t pos) {
    while (pos > 0 && pos < s.size() && (static_cast<unsigned char>(s[pos]) & 0xC0) == 0x80)
        --pos;
    return pos;
}

size_t utf8Ceil(const std::string& s, size_t pos) {
    while (pos < s.size() && (static_cast<unsigned char>(s[pos]) & 0xC0) == 0x80)
        ++pos;
    return pos;
}

std::string truncateMiddle(const std::string& s, size_t budget) {
    if (s.size() <= budget) return s;
    const size_t head = utf8Floor(s, budget * 2 / 3);
    const size_t tailStart = utf8Ceil(s, s.size() - budget / 4);
    return s.substr(0, head) + "\n…（中间省略 " +
           std::to_string(tailStart - head) + " 字符）…\n" +
           s.substr(tailStart);
}

std::string kindLabel(const std::string& kind) {
    if (kind == ck::Array) return "数组/线性表";
    if (kind == ck::List) return "列表";
    if (kind == ck::LinkedList) return "链表";
    if (kind == ck::Stack) return "栈";
    if (kind == ck::Queue) return "队列";
    if (kind == ck::Deque) return "双端队列";
    if (kind == ck::CircularQueue) return "循环队列";
    if (kind == ck::Tree) return "树";
    if (kind == ck::Heap) return "堆";
    if (kind == ck::Graph) return "图";
    if (kind == ck::HashMap) return "哈希表";
    if (kind == ck::Map) return "映射";
    if (kind == ck::Set) return "集合";
    if (kind == ck::Object) return "对象";
    return "未知结构";
}

std::string eventLabel(const std::string& event) {
    if (event == ev::Line) return "执行到新的一行";
    if (event == ev::Call) return "调用函数，压入新栈帧";
    if (event == ev::Return) return "函数返回，弹出栈帧";
    if (event == ev::Exception) return "抛出异常";
    if (event == ev::VarDecl) return "声明变量";
    if (event == ev::Assignment) return "赋值";
    if (event == ev::ScopeExit) return "离开作用域，局部变量销毁";
    if (event == ev::ProgramEnd) return "程序结束";
    return event;
}

std::string valueText(const TValue& v) {
    return v.display.empty() ? std::string("?") : v.display;
}

std::string localsText(const TFrame& frame, size_t maxVars) {
    std::ostringstream os;
    size_t shown = 0;
    for (const auto& v : frame.locals) {
        if (shown >= maxVars) {
            os << ", …(共 " << frame.locals.size() << " 个)";
            break;
        }
        if (shown) os << ", ";
        os << v.name << "=" << valueText(v.value);
        ++shown;
    }
    return os.str();
}

std::string stepBrief(const TStep& s) {
    std::ostringstream os;
    os << "第" << s.stepIndex << "步 · 第" << s.line << "行 · "
       << (s.function.empty() ? "?" : s.function) << " · " << eventLabel(s.event);
    if (!s.frames.empty()) {
        const std::string vars = localsText(s.frames.front(), 6);
        if (!vars.empty()) os << " | 变量: " << vars;
    }
    if (!s.addedIds.empty() || !s.removedIds.empty() || !s.changedIds.empty()) {
        os << " | Δ";
        for (const auto& id : s.addedIds) os << " +" << id;
        for (const auto& id : s.removedIds) os << " -" << id;
        for (const auto& id : s.changedIds) os << " ~" << id;
    }
    return os.str();
}

std::string objectText(const TObject& o) {
    std::ostringstream os;
    os << "  " << o.id << " : " << o.typeName << " → " << kindLabel(o.kind);
    if (o.truncated) os << "（仅显示前 " << o.elements.size() << " 项，共 " << o.totalSize << " 项）";
    os << "\n";
    size_t shown = 0;
    for (const auto& e : o.elements) {
        if (shown >= 12) {
            os << "    …(共 " << o.elements.size() << " 项)\n";
            break;
        }
        os << "    [" << e.key << "]";
        if (!e.role.empty()) os << "(" << e.role << ")";
        os << " = " << valueText(e.value) << "\n";
        ++shown;
    }
    shown = 0;
    for (const auto& edge : o.edges) {
        if (shown >= 12) {
            os << "    …(共 " << o.edges.size() << " 条边)\n";
            break;
        }
        os << "    " << edge.fromId << " -" << edge.label << "-> " << edge.toId << "\n";
        ++shown;
    }
    return os.str();
}

std::string stepFull(const TStep& s) {
    std::ostringstream os;
    os << "【当前步】" << stepBrief(s) << "\n";
    for (const auto& f : s.frames) {
        os << "  栈帧 " << f.frameId << " " << f.function << " (第" << f.line << "行): "
           << localsText(f, 12) << "\n";
    }
    if (!s.objects.empty()) {
        os << "  堆对象/容器:\n";
        for (const auto& o : s.objects) os << objectText(o);
    }
    if (!s.stdoutDelta.empty()) os << "  本步输出: " << s.stdoutDelta << "\n";
    if (!s.diagnostic.empty()) os << "  本步诊断: " << s.diagnostic << "\n";
    return truncateMiddle(os.str(), kFullStepBudget);
}

std::string structureSummary(const std::vector<TObject>& objects) {
    std::ostringstream os;
    for (const auto& o : objects) {
        if (o.kind == ck::Object || o.kind == ck::Unknown) continue;
        os << o.id << " " << o.typeName << " → " << kindLabel(o.kind)
           << "（规模 " << (o.totalSize > 0 ? o.totalSize
                                           : static_cast<int>(o.elements.size())) << "）";
        for (const auto& e : o.elements) {
            if (e.role == role::Head || e.role == role::Top ||
                e.role == role::Front || e.role == role::Root) {
                os << " " << e.role << "=" << valueText(e.value);
                break;
            }
        }
        os << "\n";
    }
    return truncateMiddle(os.str(), kStructureBudget);
}

std::string lastLines(const std::string& text, int count) {
    std::vector<std::string> lines;
    std::istringstream is(text);
    std::string line;
    while (std::getline(is, line)) lines.push_back(line);
    std::ostringstream os;
    const size_t start = lines.size() > static_cast<size_t>(count)
                             ? lines.size() - static_cast<size_t>(count) : 0;
    for (size_t i = start; i < lines.size(); ++i) os << lines[i] << "\n";
    return truncateMiddle(os.str(), kStdoutBudget);
}

std::string diagnosticsText(const TTrace& trace) {
    std::ostringstream os;
    for (const auto& d : trace.diagnostics) {
        os << d.kindName();
        if (d.line > 0) os << " 第" << d.line << "行";
        os << ": " << d.message << "\n";
    }
    return truncateMiddle(os.str(), kDiagnosticBudget);
}

}  // namespace

std::string build(const Input& in) {
    std::ostringstream os;
    os << "语言: " << (in.language.empty() ? std::string("未知") : in.language) << "\n";

    if (!in.source.empty())
        os << "=== 源代码 ===\n" << truncateMiddle(in.source, kSourceBudget) << "\n";

    if (in.trace && !in.trace->steps.empty()) {
        const TTrace& trace = *in.trace;
        os << "后端: " << trace.backend << "，共 " << trace.steps.size() << " 步\n";

        const int n = static_cast<int>(trace.steps.size());
        if (in.currentStep >= 0 && in.currentStep < n) {
            const int cur = in.currentStep;
            for (int i = std::max(0, cur - 2); i < cur; ++i)
                os << "【前序】" << truncateMiddle(stepBrief(trace.steps[i]), kNeighbourBudget) << "\n";
            os << stepFull(trace.steps[cur]);
            for (int i = cur + 1; i <= std::min(n - 1, cur + 2); ++i)
                os << "【后续】" << truncateMiddle(stepBrief(trace.steps[i]), kNeighbourBudget) << "\n";
            const std::string structure = structureSummary(trace.steps[cur].objects);
            if (!structure.empty()) os << "=== 数据结构摘要 ===\n" << structure;
        } else {
            os << "【首步】" << truncateMiddle(stepBrief(trace.steps.front()), kNeighbourBudget) << "\n";
            if (n > 1)
                os << "【末步】" << truncateMiddle(stepBrief(trace.steps.back()), kNeighbourBudget) << "\n";
            const std::string structure = structureSummary(trace.steps.back().objects);
            if (!structure.empty()) os << "=== 数据结构摘要（程序结束时）===\n" << structure;
        }

        const std::string out = lastLines(trace.stdoutFull, 10);
        if (!out.empty()) os << "=== 程序输出（最近 10 行）===\n" << out;
    }

    if (in.trace && !in.trace->diagnostics.empty())
        os << "=== 诊断信息 ===\n" << diagnosticsText(*in.trace);

    size_t shown = 0;
    for (const auto& entry : in.entries) {
        if (shown >= 2) break;
        os << "=== 知识库/错题本条目：" << entry.first << " ===\n"
           << truncateMiddle(entry.second, kEntryBudget) << "\n";
        ++shown;
    }

    return os.str();
}

std::string offlineExplain(const TTrace& trace, int stepIndex) {
    std::ostringstream os;
    os << "【离线模式】以下讲解由规则直接从真实执行轨迹生成，未调用 AI。\n\n";
    if (stepIndex < 0 || stepIndex >= static_cast<int>(trace.steps.size())) {
        os << "没有可讲解的执行步。请先运行代码。";
        return os.str();
    }
    const TStep& s = trace.steps[stepIndex];
    os << "第 " << s.stepIndex << " 步：源文件第 " << s.line << " 行，函数 "
       << (s.function.empty() ? "?" : s.function) << "，事件：" << eventLabel(s.event) << "。\n";

    if (!s.frames.empty()) {
        const TFrame& inner = s.frames.front();
        os << "当前栈帧 " << inner.frameId << "（" << inner.function << "）的局部变量：\n";
        for (const auto& v : inner.locals)
            os << "  " << v.name << " (" << v.type << ") = " << valueText(v.value) << "\n";

        if (stepIndex > 0) {
            const TStep& prev = trace.steps[stepIndex - 1];
            if (!prev.frames.empty()) {
                for (const auto& v : inner.locals) {
                    for (const auto& pv : prev.frames.front().locals) {
                        if (pv.name == v.name && pv.value.display != v.value.display)
                            os << "  变化：" << v.name << " 由 " << valueText(pv.value)
                               << " 变为 " << valueText(v.value) << "\n";
                    }
                }
            }
        }
    }

    for (const auto& id : s.addedIds) {
        const TObject* o = s.findObject(id);
        os << "新增对象 " << id << (o ? "（" + o->typeName + " → " + kindLabel(o->kind) + "）" : "") << "\n";
    }
    for (const auto& id : s.removedIds) os << "对象 " << id << " 离开可见范围\n";
    for (const auto& id : s.changedIds) {
        const TObject* o = s.findObject(id);
        os << "对象 " << id << " 内容更新"
           << (o ? "（" + o->typeName + "，现有 " + std::to_string(o->elements.size()) + " 项）" : "")
           << "\n";
    }
    if (!s.stdoutDelta.empty()) os << "本步输出：" << s.stdoutDelta << "\n";
    if (!s.diagnostic.empty()) os << "本步诊断：" << s.diagnostic << "\n";

    if (!trace.diagnostics.empty()) {
        os << "\n运行诊断：\n";
        for (const auto& d : trace.diagnostics) {
            os << "  " << d.kindName();
            if (d.line > 0) os << "（第 " << d.line << " 行）";
            os << "：" << d.message << "\n";
        }
    }
    return os.str();
}

}  // namespace ai_context