# 架构

## 总体流水线

```
用户代码 (C++ / Python)
   │  TraceSession::run(RunRequest)
   ▼
后端选择 makeBackend(language, backend, tools)
   ├─ gdb_cpp        g++ -g -O0 -std=c++17 → gdb --batch -x ds_trace.py
   ├─ python_tracer  子进程 python tracers/python_tracer.py（sys.settrace）
   ├─ interpreter    内置 C++ 子集解释器（离线兜底）
   └─ golden         回放 tests/golden/*.json 录制轨迹
   │  子进程 stdout：NDJSON（哨兵 "@@DS@@ "）
   ▼
NdjsonCollector（行/总量上限、记录路由、步骤重编号）
   ▼
TTrace（trace_model v2 契约）
   ▼
infer::annotateTrace  结构推断（类型名 → 形状 → 角色）
   ▼
完整 groupStep → presentation projection（仅场景可见性，不改 trace）
   ▼
┌──────────────┬─────────────────────────┬──────────────────────────┐
│ GUI          │ CLI                     │ Web 查看器                │
│ toLegacyTrace│ ds_run：serializeTrace  │ 读 ds_run JSON，客户端    │
│ → 面板/场景  │ → JSON（stdout 或文件） │ 重跑 infer+投影+layouts   │
│ 播放/动画/PNG│                         │ → SVG 播放/动画/PNG       │
└──────────────┴─────────────────────────┴──────────────────────────┘
```

核心库 `ds_core` 刻意不依赖 Qt Widgets（仅 QtCore 用于字符串/JSON 之外的少量设施），
因此 GUI、`ds_run`、`ds_tests`、`test_runner`、`ai_eval` 共享同一套后端与推断代码。

## 模块地图

| 模块 | 位置 | 职责 |
| --- | --- | --- |
| trace_model v2 | `code_analysis/include/trace_model.h` | TTrace/TStep/TFrame/TVariable/TObject/TElement/TValue/TDiagnostic；容器 kind、元素 role、值 kind 的受控词表。**`visualization_data.h` 一行未改**，旧接口经适配层兼容 |
| 后端接口 | `trace_backend.h/.cpp`、`backends/*` | ITraceBackend：name/available/run/classViews；RunRequest 携带语言、源码、步数/时间预算、ToolchainConfig |
| 进程传输 | `process_runner.cpp` | Windows：CreatePipe + 排水线程 + job object（kill-on-close）+ 墙钟强杀；POSIX：fork/exec + poll（未实测）。argv 向量启动，绝不经过 shell |
| 工具链探测 | `toolchain_config.cpp` | config.local.json → 环境变量 DS_GXX/DS_GDB/DS_PYTHON → 已知安装目录 → PATH；GDB 额外做内嵌 Python ≥3.10 能力探测 |
| 运行工作区 | `backend_support.cpp` | `build/runs/<id>/` 固定文件名；成功删除、失败保留（上限 12）；编译器错误正则解析 |
| NDJSON 协议 | `trace_json.cpp` | 记录类型 meta/step/diagnostic/end；单行 1 MB、总量 16 MB 上限；end 之后忽略 step；stdoutFull 由 stdoutDelta 累积、可被 end 覆盖 |
| 共享追踪设施 | `tracers/ds_common.py` | 哨兵与 UTF-8 显式编码、Budget（步数/墙钟/深度）、IdentityRegistry、SnapshotBuilder（深度 6 / 宽度 100 / 对象 5000 / 帧 64 上限）、diff_ids |
| Python 追踪器 | `tracers/python_tracer.py` | sys.settrace 行/调用/返回/异常事件；StdoutTee  tee 程序输出；heapq 包装打 CK_HEAP 提示；finally 必发 program_end |
| GDB 驱动 | `tracers/ds_trace.py` | main 断点 + 用户函数断点兜底；step/next 启发式 + finish 逃逸；libstdc++ pretty-printer 注册；容器真实规模读取（_M_finish-_M_start 等）；inferior stdout 重定向到文件增量读取（CRLF 归一）；异常退出码诊断 |
| 结构推断 | `structure_infer.cpp` | 三层：类型名映射（conf 1.0）→ 形状启发式（链 0.9 / 树 0.9 / 循环 0.6 / 矩阵 0.6 / 桶链 0.6 / 邻接表 0.5）→ 角色标注（top/front/rear/head/tail）；annotateTrace 幂等；手动改判覆盖并释放被吸收对象 |
| 展示投影 | `ui/graphics/scene_projection.*`、`web/js/scene_projection.js` | 完整 groupStep 之后仅计算 visibleGroups、隐藏/可见对象 ID 与 hasVisibleScene；严格隐藏独立标量指针包装，保留被引用目标、普通对象与结构内部标量；不改原始 trace、推断或布局 |
| 布局 | `ui/graphics/layouts.cpp` | 纯函数：TStep → 单元格/边/角色几何。数组网格、栈竖排、队列横排、链表节点+箭头、树分层不相交子树带、堆、map 键值对、图圆形/矩阵、哈希桶链、循环队列环。确定性、无重叠、越界检查有单元测试 |
| 场景渲染 | `ui/graphics/ds_items/scene_builder/ds_scene_widget` | QGraphicsView 自绘（无 WebEngine）；单一 220ms OutCubic progress 驱动可打断增量动画；完整 bounds、白底 2 倍 PNG 导出 |
| 播放控制 | `ui/mainwindow.*`、`web/js/app.js` | 应用编排层各持有一个可取消 single-shot 计时器；自动 tick 复用手动步骤更新链，区分自动 tick 与用户导航；加载/运行/改判/导出使旧回调失效 |
| 旧轨迹适配 | `trace_adapter.cpp` | 解释器 legacy trace ↔ v2 双向：值解析、帧序反转、成员扁平化、ptr→Ref 边、数字键数值排序、diff 重建 |
| AI 接地上下文 | `ai_context_builder.cpp` | 语言/源码/后端/前序-当前-后续步/结构摘要/最近输出/诊断/≤2 条错题本；预算 <14000 字符；UTF-8 安全截断 |
| 本地检索 | `ai_retrieval.cpp` | ASCII 词 + CJK bigram 分词、相关性打分、确定性排序；离线讲解模板兜底 |
| AI 传输 | `ai_analyzer.cpp` | Windows WinHTTP；POSIX curl `--config -`（密钥经 stdin，不入 argv） |
| 错题本索引 | `knowledgebook/notebook_index.cpp` | front matter（错误类型/关联知识点/创建时间，全/半角冒号均可）解析与生成；splitLinks；notebookTokens |
| Markdown | `knowledgebook/markdownparser.cpp` | 标题/表格/列表/代码块/引用/链接；HTML 转义；javascript:/data: 链接去活；缺图占位 |
| 网页前端 | `web/js/*.js` | 与 Qt 全功能对齐：classic script + `DS` 命名空间。model/infer/layouts/scene 回放；markdown/notebook/retrieval/aicontext/highlight 为 C++ 同名逻辑逐行移植；editor/execview/ai/kb/settings/help 复刻桌面 GUI；app/server 编排 |
| 网页本地服务 | `web/serve.py` | 可选、仅标准库：静态伺服 web/ + `/api/run`（ds_run）+ `/api/probe`、`/api/config`（ds_probe）+ `/api/kb/*` CRUD + `/api/ai` 服务端代理 + `/api/examples`。仅绑 127.0.0.1；argv 不经 shell；体量/枚举/containment 校验；运行与写盘串行 |
| 布局地面真值 | `tools/layout_dump.cpp` | 复用 ds_core + layouts.cpp，对每步输出 groups/objects(含角色)/layouts 几何 JSON；可选 `--projection` 独立输出展示投影，作为 JS 移植的对照基准 |
| 逻辑地面真值 | `tools/parity_dump.cpp` | 单源复用 markdownparser/notebook_index/ai_context/ai_retrieval/code_highlighter/interpreter classViews，输出 JSON 供 parity_full 比对 |
| 移植 parity | `tests/web/parity.mjs` + `parity_full.mjs` | Node vm 加载 web/js，逐 fixture 与 layout_dump / parity_dump 输出比对（坐标 eps 1e-6、字符串/HTML/span/顺序精确）；ctest `web_parity` / `web_parity_full` |

## 轨迹契约要点（v2）

- **步**：stepIndex、event（line/call/return/exception/program_end）、line、function、frames（内层在前）、objects、addedIds/removedIds/changedIds、stdoutDelta、diagnostic。
- **对象**：id、typeName、kindHint（array/linkedlist/stack/queue/deque/circularqueue/tree/heap/graph/matrix/hashmap/map/set/object）、elements（key/role/value）、edges（fromId/toId/label/kind）、truncated、totalSize。
- **值**：kind（int/float/bool/string/none/ref/unknown）、display、refId（指向对象 id）。
- **诊断**：compile_error/runtime_error/step_limit/timeout/backend_unavailable，附 line 与中文消息。
- **类视图（可选 additive）**：顶层 `classViews` 仅内置解释器后端非空（继承深度/派生类/数据成员/方法签名/vtable，
  只读序列化 `visualization_data.h` 的 ClassView）；**为空时省略该键**，golden 轨迹字节不变；parse 容忍缺失。

## 推断、投影与布局的边界

推断只读 TTrace，不接触后端细节；布局只读推断后的 TStep，不碰 Qt 事件循环。
展示投影在完整 `groupStep()` 之后运行，只决定场景可见性；场景、空状态、低置信提示、改判列表和 PNG guard 共用同一结果。
它不过滤执行视图、stdout、诊断、AI 上下文或原始 trace，也不修改对象契约、单元格 ID 和布局几何。
三者都是纯函数，因此 `ds_tests` 能在无显示器、无工具链的环境下覆盖几何、推断与投影分支。

播放属于应用编排层而不是布局或场景层。两端各只有一个待发计时器，自动 tick 与手动导航复用同一步骤应用链；
用户导航、加载、运行、改判和导出会暂停，动画结束不是推进条件。场景动画可打断且不拥有步骤状态。

## 网页前端（web/）

网页前端是 TTrace JSON 的**第三个消费端**（GUI、ds_run 之外），与 Qt 桌面**全功能对齐**。它不引入新的轨迹契约：
`ds_run` 输出的 JSON 已含 annotateTrace 的 kind/explanation/confidence/alternatives/roles，
但**分组（members/variant）与布局几何不序列化**——渲染端在绘制时自行重跑推断与布局。
因此 web 把 `structure_infer.cpp`、展示投影与 `layouts.cpp` 移植为 JS（`infer.js`/`scene_projection.js`/`layouts.js`），
在浏览器里对每步重跑 `annotateStep → groupStep → projectStep → layoutGroup`，与 GUI 完全同序。
投影只遍历可见 groups，布局仍读取完整 step 以保留对象解析和引用关系。
唯一 additive 扩展是可选顶层 `classViews`（见契约要点），供执行视图的类定义绿卡。

- **服务模式（http://127.0.0.1，全功能）**：`python web/serve.py`。运行 Ctrl+R、知识手册全 CRUD、
  在线 AI（服务端代理）、设置写盘均在此模式。深色三栏布局复刻主窗口 splitter：
  代码列（编辑器 + 控制条）| 视图 tabs（执行视图 / 数据结构）| 可折叠 AI 侧栏；状态条显示后端可用性。
- **静态模式（file://，离线只读子集）**：双击 `web/index.html`，无构建、无 CDN、无网络。
  classic script + `window.DS` 命名空间（file:// 下 ES module 被 CORS 拦截）。
  回放 + 可编辑编辑器 + 离线解释 + 内置 KB 快照（`js/kb_bundle.js`，`scripts/make_web_kb.py` 生成）浏览/检索/接地检索 + 改判 + PNG。
  运行/写盘/在线 AI 诚实禁用并提示；「收录本次错误」改为下载 .md。此模式不探活、不发任何请求。
- **AI 代理**：密钥只留服务端（`config.local.json` / env `DS_API_KEY`）；`POST /api/ai` 由 serve.py
  用 `http.client` 非流式转发 DeepSeek，jobId + `/api/ai/cancel` 关 socket 真取消；无键 503 诚实提示离线。
  `/api/config`、`/api/probe`、`/api/health` 只回 `hasKey`/端点/模型，**密钥永不下发浏览器**。
  离线/无键时 `aicontext.js` 的 offlineExplain + `retrieval.js` top-2 检索 Markdown 气泡，与 Qt 同语义。
- **正确性 backbone**：`tools/layout_dump.cpp`（几何）与 `tools/parity_dump.cpp`（markdown/notebook/ai/highlight/classviews）
  用 C++ 原实现导出地面真值；`tests/web/parity.mjs`（ctest `web_parity`，6771 项 / 46 fixture）与
  `parity_full.mjs`（ctest `web_parity_full`，2120 项 / 34 fixture）在 Node vm 中逐 fixture 比对
  （坐标 eps 1e-6、字符串/HTML/span/顺序精确）。JS 与 C++ 漂移即测试红。
  唯一刻意排除项：结构标题宽度（Qt 用 QFontMetrics、JS 用 canvas measureText），只影响场景总宽、不影响单元几何。
- **移植保真要点**：nodeCell 的 48 字符截断在 C++ 按字节、JS 用 TextEncoder 按 UTF-8 字节；
  运算次序、id 方案（`/node`、`#k`、`/m<i>,<j>`、`/b<key>` 等）、帽值（链 32 / 图 30 / 节点 500）逐字保留；
  notebookTokens 的 ASCII 词 + CJK bigram、front matter 全/半角冒号与 CRLF、matchErrors 权重（errorType×3/title×2/body×1）逐字保留。

### 本地服务的安全边界（web/serve.py）

- 仅绑 `127.0.0.1`；静态 GET 限定 web/ 内（resolve + commonpath  containment，挡 `..` 与编码穿越），无目录列表。
- `POST /api/run`：Content-Length 帽 256 KB（读前 413）；language/backend 枚举校验
  （**排除 golden**——不接受客户端控制的文件路径）；steps/timeout 钳制到 [1,20000]/[100,120000]。
- 源码写入一次性临时目录，subprocess 以 argv 向量启动 ds_run（**绝不经过 shell**），cwd=仓库根；
  `threading.Semaphore(1)` 串行化运行（GDB 重），10 s 等待失败→503；子进程超时→504；finally 清理临时目录。
- **没有沙箱**：与 GUI 一致，被运行的代码以当前用户权限真实执行。服务只是把 ds_run 包了一层 HTTP，
  不增加任何隔离。请不要通过它运行不可信代码。
- 知识手册端点：`safe_kb_rel` 限定 `knowledgebook/{KnowledgeBase,ErrorNotebook}`，resolve + commonpath
  挡 `..` / 编码分隔符 / 符号链接逃逸；1 MB 单文件 / 8 MB list / 4 MB 图片帽；写操作 `KB_LOCK` 串行；
  move 做图片改名去重（`_N`）+ 重写 md 引用 + syncErrorTypes；`/api/kb/image` 仅 IMAGE_EXTS。
- 配置端点：`/api/config` GET 掩码（hasKey/endpoint/model/路径），POST 白名单字符串字段经 `ds_probe save`
  写 `config.local.json`（gitignore）；apiKey 写_only，响应与日志均不含密钥。`/api/probe` 复用
  `ToolchainConfig::load/probeAvailability`（ds_probe 单源），桌面与网页的发现规则不漂移。
- AI 代理：`/api/ai` 服务端持钥转发（非流式），jobId 正则校验；`/api/ai/cancel` 关闭对应 socket 真取消；
  无键 503、上游错误 502、超时 504，均不泄漏密钥或 traceback。