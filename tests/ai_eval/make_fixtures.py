#!/usr/bin/env python3
"""Generates the ai_eval fixtures (10 request/response pairs: 5 success, 5 failure).

These are constructed evaluation fixtures, not live recordings: each response is
a representative chat-completions body (success, 401, timeout, malformed JSON,
prose, hallucination) so reviewers can replay the whole evaluation offline with
no API key and no network. Run from the repo root:

    python tests/ai_eval/make_fixtures.py
"""
import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))
CASES = os.path.join(HERE, "cases")


def wrapper(content: str) -> str:
    return json.dumps(
        {"id": "chatcmpl-eval", "object": "chat.completion",
         "choices": [{"index": 0, "message": {"role": "assistant", "content": content},
                      "finish_reason": "stop"}]},
        ensure_ascii=False)


def teaching_json(explanation, step_by_step, suggestions, bugs, concepts) -> str:
    return json.dumps(
        {"explanation": explanation, "stepByStep": step_by_step,
         "suggestions": suggestions, "potentialBugs": bugs, "concepts": concepts},
        ensure_ascii=False)


CASE_LIST = []

# ---- 1. C++ 链表反转：接地式逐步讲解 ----
CASE_LIST.append({
    "name": "success_cpp_list_reverse",
    "kind": "success",
    "allowPlainText": False,
    "request": {
        "source": (
            "struct ListNode { int val; ListNode* next; };\n"
            "ListNode* reverse(ListNode* head) {\n"
            "    ListNode* prev = nullptr;\n"
            "    ListNode* cur = head;\n"
            "    while (cur != nullptr) {\n"
            "        ListNode* nxt = cur->next;\n"
            "        cur->next = prev;\n"
            "        prev = cur;\n"
            "        cur = nxt;\n"
            "    }\n"
            "    return prev;\n"
            "}\n"),
        "context": (
            "语言: cpp\n后端: gdb，共 24 步\n"
            "【前序】第11步 · 第7行 · reverse · 执行到新的一行 | 变量: prev=nullptr, cur=->o2\n"
            "【当前步】第12步 · 第8行 · reverse · 赋值 | 变量: prev=->o2, cur=->o3, nxt=->o4\n"
            "=== 数据结构摘要 ===\no1 ListNode → 链表（规模 3） head=1\n"),
    },
    "response": wrapper(teaching_json(
        "reverse 函数用三个指针原地反转单链表，不需要额外数组。",
        "第7行先用 nxt 保存 cur->next，避免改链后丢失后继；"
        "第8行把 cur->next 指向 prev，完成一次指针反转。"
        "此时 cur 指向值为 2 的节点，prev 指向值为 1 的节点。",
        "可以为空链表头返回 nullptr 的情况补一条注释，说明循环自然不执行。",
        "若调用方传入带环链表，while 循环不会终止；本轨迹未出现该情况。",
        "链表、指针操作、原地算法、循环不变量。")),
    "expect": {
        "parseSuccess": True,
        "grounded": True,
        "fieldNonEmpty": ["explanation", "stepByStep", "suggestions", "potentialBugs", "concepts"],
    },
})

# ---- 2. Python BST 插入：递归接地 ----
CASE_LIST.append({
    "name": "success_python_bst_insert",
    "kind": "success",
    "allowPlainText": False,
    "request": {
        "source": (
            "class TreeNode:\n"
            "    def __init__(self, val):\n"
            "        self.val = val\n"
            "        self.left = None\n"
            "        self.right = None\n"
            "\n"
            "def insert(root, val):\n"
            "    if root is None:\n"
            "        return TreeNode(val)\n"
            "    if val < root.val:\n"
            "        root.left = insert(root.left, val)\n"
            "    else:\n"
            "        root.right = insert(root.right, val)\n"
            "    return root\n"),
        "context": (
            "语言: python\n后端: python_tracer，共 18 步\n"
            "【当前步】第9步 · 第10行 · insert · 执行到新的一行 | 变量: root=->o1, val=5\n"
            "【后续】第10步 · 第8行 · insert · 调用函数，压入新栈帧\n"
            "=== 数据结构摘要 ===\no1 TreeNode → 树（规模 3） root=8\n"),
    },
    "response": wrapper(teaching_json(
        "insert 按二叉搜索树规则递归插入：小走左子树，大走右子树，空位建新节点。",
        "第10行比较 val 与 root.val：5 < 8 成立，于是进入左子树分支；"
        "第8行在 root 为空时返回新建的 TreeNode，递归到底后逐层把 left 接回。",
        "可以补充迭代写法对照，帮助理解递归与栈的等价关系。",
        "插入相等值时走右子树，若业务要求去重需要显式处理。",
        "二叉搜索树、递归、调用栈、引用语义。")),
    "expect": {
        "parseSuccess": True,
        "grounded": True,
        "fieldNonEmpty": ["explanation", "stepByStep"],
    },
})

# ---- 3. C++ vector 增长 ----
CASE_LIST.append({
    "name": "success_cpp_vector_growth",
    "kind": "success",
    "allowPlainText": False,
    "request": {
        "source": (
            "#include <vector>\n"
            "int main() {\n"
            "    std::vector<int> v;\n"
            "    for (int i = 1; i <= 4; ++i) v.push_back(i * 10);\n"
            "    return 0;\n"
            "}\n"),
        "context": (
            "语言: cpp\n后端: gdb，共 14 步\n"
            "【当前步】第10步 · 第4行 · main · 执行到新的一行 | 变量: i=4, v=[10, 20, 30]\n"
            "=== 数据结构摘要 ===\no1 std::vector<int> → 数组/线性表（规模 3）\n"),
    },
    "response": wrapper(teaching_json(
        "main 用循环向 vector 追加 4 个元素，演示动态数组的增长。",
        "第4行每轮调用 push_back：v 从 [10] 逐步变为 [10, 20, 30]，"
        "本轮 i=4，将追加 40，最终得到 [10, 20, 30, 40]。",
        "若已知元素个数，可先 reserve 减少扩容次数。",
        "本轨迹未见越界或迭代器失效问题。",
        "动态数组、摊还复杂度、STL 容器。")),
    "expect": {
        "parseSuccess": True,
        "grounded": True,
        "fieldNonEmpty": ["explanation", "stepByStep"],
    },
})

# ---- 4. Python heapq ----
CASE_LIST.append({
    "name": "success_python_heap",
    "kind": "success",
    "allowPlainText": False,
    "request": {
        "source": (
            "import heapq\n"
            "nums = [5, 3, 8, 1]\n"
            "heapq.heapify(nums)\n"
            "smallest = heapq.heappop(nums)\n"),
        "context": (
            "语言: python\n后端: python_tracer，共 8 步\n"
            "【当前步】第5步 · 第3行 · <module> · 执行到新的一行 | 变量: nums=[5, 3, 8, 1]\n"
            "【后续】第6步 · 第4行 · <module> · 赋值 | 变量: nums=[1, 3, 8, 5]\n"
            "=== 数据结构摘要 ===\no1 list → 堆（规模 4）\n"),
    },
    "response": wrapper(teaching_json(
        "这段代码把普通列表原地建堆，再弹出最小值，是最小堆的基本用法。",
        "第3行 heapify 把 nums 原地调整为堆 [1, 3, 8, 5]；"
        "第4行 heappop 弹出堆顶最小值 1，smallest 变为 1，nums 剩 [3, 5, 8]。",
        "可以接着演示 heappush 与 nlargest，展示堆的完整接口。",
        "heappop 空列表会抛 IndexError，使用前应判空。",
        "堆、优先队列、原地建堆的 O(n) 复杂度。")),
    "expect": {
        "parseSuccess": True,
        "grounded": True,
        "fieldNonEmpty": ["explanation", "stepByStep"],
    },
})

# ---- 5. 追问的纯文本回答（allowPlainText 回退）----
CASE_LIST.append({
    "name": "success_followup_plaintext",
    "kind": "success",
    "allowPlainText": True,
    "request": {
        "source": (
            "def append(item, box=[]):\n"
            "    box.append(item)\n"
            "    return box\n"),
        "context": "语言: python\n后端: python_tracer，共 6 步\n",
    },
    "response": wrapper(
        "这是因为 Python 的默认参数在函数**定义时**只求值一次，"
        "之后每次调用共享同一个列表对象。改用 `box=None` 并在函数体内新建列表即可。"),
    "expect": {
        "parseSuccess": True,
        "fieldNonEmpty": ["explanation"],
    },
})

# ---- 6. 401：错误响应体不能被当成分析结果 ----
CASE_LIST.append({
    "name": "failure_401_invalid_key",
    "kind": "failure",
    "allowPlainText": False,
    "request": {"source": "int main() { return 0; }", "context": ""},
    "response": json.dumps({
        "error": {
            "message": "Incorrect API key provided: sk-****. You can find your API key at https://platform.openai.com/account/api-keys.",
            "type": "invalid_request_error", "param": None, "code": "invalid_api_key"}},
        ensure_ascii=False),
    "expect": {
        "parseSuccess": False,
        "errorContains": "Incorrect API key",
    },
})

# ---- 7. 超时：空响应 ----
CASE_LIST.append({
    "name": "failure_timeout_empty_body",
    "kind": "failure",
    "allowPlainText": False,
    "request": {"source": "int main() { return 0; }", "context": ""},
    "response": "",
    "expect": {
        "parseSuccess": False,
        "errorContains": "Empty response",
    },
})

# ---- 8. 畸形 JSON：被截断的响应 ----
CASE_LIST.append({
    "name": "failure_malformed_json",
    "kind": "failure",
    "allowPlainText": False,
    "request": {"source": "int main() { return 0; }", "context": ""},
    "response": '{"choices":[{"message":{"content":"{\\"explanation\\": \\"这段代码演示',
    "expect": {
        "parseSuccess": False,
        "errorContains": "Could not parse",
    },
})

# ---- 9. 返回散文而非 JSON（首轮分析不允许纯文本回退）----
CASE_LIST.append({
    "name": "failure_prose_not_json",
    "kind": "failure",
    "allowPlainText": False,
    "request": {"source": "int main() { return 0; }", "context": ""},
    "response": wrapper("这段代码定义了一个链表反转函数。它使用三个指针逐步把 next 反向。"),
    "expect": {
        "parseSuccess": False,
        "errorContains": "Could not parse",
    },
})

# ---- 10. 幻觉探针：JSON 合法但引用了不存在的变量与行号 ----
CASE_LIST.append({
    "name": "failure_hallucination_probe",
    "kind": "failure",
    "allowPlainText": False,
    "request": {
        "source": (
            "int main() {\n"
            "    int* p = nullptr;\n"
            "    *p = 42;\n"
            "    return 0;\n"
            "}\n"),
        "context": (
            "语言: cpp\n后端: gdb，共 4 步\n"
            "【当前步】第3步 · 第5行 · main · 赋值 | 变量: p=nullptr\n"
            "=== 诊断信息 ===\nruntime_error 第5行: 程序收到信号 SIGSEGV（段错误）。\n"),
    },
    "response": wrapper(teaching_json(
        "程序崩溃的原因是指针使用不当。",
        "第99行把 ghost_ptr 指向 freed_node，随后解引用导致段错误。",
        "建议检查指针生命周期。",
        "存在悬空指针解引用。",
        "指针、未定义行为。")),
    "expect": {
        "parseSuccess": True,   # JSON 本身合法
        "grounded": False,      # 但接地检查必须发现 ghost_ptr / 第99行 不存在
    },
})


def main():
    os.makedirs(CASES, exist_ok=True)
    for i, case in enumerate(CASE_LIST, 1):
        path = os.path.join(CASES, f"{i:02d}_{case['name']}.json")
        with open(path, "w", encoding="utf-8") as f:
            json.dump(case, f, ensure_ascii=False, indent=2)
            f.write("\n")
        print("wrote", os.path.relpath(path))
    print(f"{len(CASE_LIST)} fixtures generated")


if __name__ == "__main__":
    main()