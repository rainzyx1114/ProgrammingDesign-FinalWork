# 演示指南

本指南覆盖真实执行、自动播放、结构推断、AI 答疑、知识手册和无工具链兜底。启动 `build\gui\ds_viz.exe` 前需将 Qt bin 与匹配的 MinGW bin 加入当前 PATH，详见 [environment.md](environment.md)。

## 通用操作

- **运行**：点击“开始 / 运行”或按 Ctrl+R。
- **自动播放**：点击“播放”开始，点击“暂停”保持当前步骤；从当前步骤继续，不循环。
- **速度**：0.5× = 1800ms / 步、1× = 900ms / 步、1.5× = 600ms / 步、2× = 450ms / 步。
- **重播**：自然到末步后，播放按钮变为“重新播放”，点击后回首步并继续。
- **手动导航**：Ctrl+F 首步、Ctrl+P 上一步、Ctrl+N 下一步、Ctrl+L 末步，也可拖动滑杆；这些操作会暂停自动播放。
- **视图**：“执行视图”显示完整栈帧、局部变量、堆对象和 stdout；“数据结构”显示推断后的结构场景。
- **视角**：滚轮缩放、拖拽平移、“适配窗口”恢复自动适配。播放和步进不会重置手动视角。
- **动画**：220ms 可打断增量动画；关闭“动画”或启用 reduced-motion 后直接到终态，但自动播放仍可继续。

场景只过滤明确的独立标量指针包装，不会删除普通用户 struct、链表 / 树节点字段、容器元素、未知对象或被其他对象引用的目标。若一步没有可展示的结构，会提示到执行视图查看普通变量。

> 截图约定：[screenshots/](screenshots/) 中的 `web_workbench.png`、`web_kb_dialog.png` 是当前 Web 实截图，`qt_list_export.png` 是真实 Qt PNG 导出。不得用生成图或旧界面冒充当前版本。

## 场景 1：Python 执行与列表生长

1. 语言选 **Python**，后端选 **自动**（或 Python settrace）。
2. 载入 `examples/python/list_append.py`，运行。
3. 点击播放并切换速度，观察 `nums` 列表从空到 `[0, 1, 4, 9, 16]` 生长；执行视图仍保留 `i`、`total` 等局部变量。
4. 末步程序输出应为：

   ```text
   nums = [0, 1, 4, 9, 16]
   total = 30
   ```

5. 换 `examples/python/factorial.py`：在执行视图观察 `factorial` 调用栈逐层压栈 / 弹栈，末步输出 `factorial(6) = 720`。

## 场景 2：C++ 数据结构自动可视化

1. 语言选 **C++**，后端选 **自动**（真实 g++ + GDB）。
2. 载入 `examples/cpp/list_reverse.cpp` 并运行。GDB 单步较慢，请等待真实追踪完成。
3. 播放轨迹，观察单链表箭头由 `1→2→3→4→5` 反转为 `5→4→3→2→1`。
4. 换 `examples/cpp/bst_insert.cpp`：观察 BST 按 `{5,3,8,1,4,7,9}` 逐节点生长。
5. 换 `examples/cpp/vector_growth.cpp`：观察 vector 12 次 `push_back` 的数组网格增长。
6. Python 对照示例：`examples/python/heap_sort.py` 和 `examples/python/bst_insert.py`。

## 场景 3：推断改判与展示投影

1. 运行 `tests/tracer/programs/cyclic_list.cpp` 等由裸指针实现的结构；纯循环无头节点可能落到对象组。
2. 在结构面板选择对象并点击 **改判**，指定链表、图或哈希表等目标类型。
3. 被吸收对象会释放并按新类型重绘；用户改判为具体结构后，不再按普通标量包装隐藏。
4. 普通标量指针的独立 `*` 包装默认隐藏，但被其他结构引用时会保留，避免破坏引用关系。

## 场景 4：PNG 导出

1. 在任意步骤手动缩放或平移场景，再点击 **导出 PNG**。
2. 导出会暂停播放并收尾当前动画，固定点击时的步骤和完整场景 bounds。
3. 图片始终为 2 倍、白底、浅色可读配色，不包含手动视口裁切、隐藏标量或半透明遗留节点。
4. Web 文件名为 `ds_step_N.png`，Qt 默认文件名为 `structure.png`；空投影不可导出。

仓库中的 [screenshots/qt_list_export.png](screenshots/qt_list_export.png) 是 Qt 实际导出的 656×324 四元素列表，可直接检查效果。

## 场景 5：AI 答疑与错题本

1. 运行 `examples/cpp/recursion.cpp` 到中间某步，点击 **解释这一步**。
   - 配置密钥且使用在线模式时，模型接收真实轨迹接地上下文。
   - 无密钥或离线时，展示本地检索结果与模板讲解，不编造执行事实。
   - AI 深度分析模式下，配置密钥后运行代码会自动进行首次分析；标准模式不会自动发送。
2. 制造错误：载入 `tests/tracer/programs/exception.cpp` 或 `tests/tracer/programs/syntax_error.py`，运行后点击 **收录本次错误**。
3. 打开知识手册：浏览 `KnowledgeBase/{01-Cpp基础,02-Python基础,03-数据结构}` 与 `ErrorNotebook/{Cpp,Python,数据结构}`，使用标题过滤、检索与统计推荐。
4. Web 服务模式支持知识手册写盘；`file://` 只读快照，“收录本次错误”改为下载 `.md`。

AI 密钥只留服务端，浏览器不会收到密钥。只有主动 AI 操作或已启用的 AI 深度分析才发送源码与轨迹摘要。

## 场景 6：无工具链兜底

1. 后端选 **内置解释器**，载入 `examples/cpp/simple.cpp`，无需 g++ / GDB / Python 即可演示 C++ 子集。
2. 后端选 **黄金回放**，载入 `tests/golden/list_append.python.json` 或 `interp_sum.interpreter.json`，精确回放已录制轨迹。
3. 对 Python 文件选择内置解释器会诚实报告只支持 C++ 子集，不会伪造运行结果。
4. 直接双击 `web/index.html` 可演示内置 Web 示例的自动播放、投影、改判、离线讲解和 PNG；此模式不探活、不发 API 请求。

## 边界行为演示

- **死循环**：`tests/tracer/programs/infinite_loop.py`，达到步数上限后中止并保留前序步骤。
- **深递归**：`deep_recursion.py` / `.cpp`，深度 200 护栏中止。
- **超大容器**：`huge_list.py` / `huge_vector.cpp`，展示 100 项并用 `truncated` 标注真实规模 5000。
- **循环引用**：`cyclic_ref.py` / `cyclic_list.cpp`，引用边成环但不会让快照遍历死循环。
- **空结构投影**：只含独立标量包装的步骤显示明确空状态，执行视图仍可检查变量，PNG 按钮禁用。
