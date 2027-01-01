# 演示指南

四个场景对应作业四项要求。启动 `build\gui\ds_viz.exe`（Qt bin 需在 PATH，见 environment.md）。

通用操作：**开始**（Ctrl+R）运行；Ctrl+F 首步 / Ctrl+P 上一步 / Ctrl+N 下一步 / Ctrl+L 末步，或拖动步骤滑杆；「执行视图」看栈帧/堆对象表格，数据结构区看图形。

> 截图约定：`docs/screenshots/` 下的图片须为实际界面捕获。当前仓库未附带截图——评审演示请按本指南实机操作，或自行捕获后放入该目录（勿用生成图冒充）。

## 场景 1：Python 可视化（要求①）

1. 语言选 **Python**，后端选 **自动**（或 Python settrace）。
2. 载入 `examples/python/factorial.py`，**开始**。
3. 逐步回放：调用栈面板可见 `factorial` 逐层压栈 / 弹栈，变量面板显示每层 `n` 与返回值，输出区在末步出现 `factorial(6) = 720`。
4. 换 `examples/python/list_append.py`：看列表对象元素随推导式增长。

## 场景 2：C++ 数据结构自动可视化（要求②④）

1. 语言选 **C++**，后端 **自动**（GDB 真实 g++）。
2. 载入 `examples/cpp/list_reverse.cpp`，**开始**（GDB 单步较慢，约十几秒）。
3. 数据结构区自动识别单链表（类型名 + 指针链形状），逐步看箭头反转：`1→2→3→4→5` 变 `5→4→3→2→1`。
4. 换 `examples/cpp/bst_insert.cpp`：看 BST 按 {5,3,8,1,4,7,9} 逐节点生长（树布局，父子边）。
5. 换 `examples/cpp/vector_growth.cpp`：看 vector 12 次 push_back 的数组网格增长。
6. 任一结构画面点 **导出 PNG** 保存。
7. Python 侧对照：`examples/python/heap_sort.py`（heapq 被追踪器打提示 → 自动按堆/树绘制）、`examples/python/bst_insert.py`。

## 场景 3：推断改判（要求④的兜底）

1. 运行一段用裸指针/对象组实现的结构（如 `tests/tracer/programs/cyclic_list.cpp`，纯循环无头节点会落到对象组）。
2. 在结构面板点 **改判**，选链表/图/哈希表等目标类型——被吸收的对象释放、按新类型重绘。
3. 说明：三层推断（类型名→形状→角色）+ 人工改判，承认启发式有盲区。

## 场景 4：AI 答疑与错题本（要求③）

1. 运行 `examples/cpp/recursion.cpp` 到中间某步，点 **解释这一步**。
   - 有密钥（`DS_API_KEY` 或工具链设置里填）：模型只基于真实轨迹上下文讲解。
   - 无密钥：自动落到本地检索 + 离线讲解（「变化：…」「新增对象 …」），零网络请求。
2. 制造一个错误：载入 `tests/tracer/programs/exception.cpp`（C++，throw）或 `tests/tracer/programs/syntax_error.py`（Python），运行后诊断面板显示错误，点 **收录本次错误** → 生成带 front matter 的错题条目。
3. 打开知识库/错题本面板：按知识点检索（分词 + CJK bigram），浏览 `KnowledgeBase/{01-Cpp基础,02-Python基础,03-数据结构}` 与 `ErrorNotebook/{Cpp,Python,数据结构}` 的真实条目。

## 场景 5：无工具链兜底（评审环境保险）

1. 后端选 **内置解释器**，载入 `examples/cpp/simple.cpp`（C++ 子集：数组 + while 求和）——无需 g++/gdb/Python。
2. 后端选 **黄金回放**，载入 `tests/golden/list_append.python.json` 或 `interp_sum.interpreter.json`——精确回放录制轨迹，任何环境可演示。
3. 对 Python 文件选内置解释器会诚实报「只支持 C++ 子集」，不假装能跑。

## 边界行为演示（可选）

- 死循环：`tests/tracer/programs/infinite_loop.py`，步数上限中止并保留前序步骤（诊断：步数超过上限）。
- 深递归：`deep_recursion.py` / `.cpp`，深度 200 护栏中止（两种语言一致）。
- 超大容器：`huge_list.py` / `huge_vector.cpp`，展示 100 项 + truncated 标注真实规模 5000。
- 循环引用：`cyclic_ref.py` / `cyclic_list.cpp`，引用边成环不死循环。