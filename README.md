# ProgrammingDesign-FinalWork

PKU 程序设计实习课程大作业（码上搞定队）——**C++ / Python 双语言代码执行可视化教学平台**。

在原项目（C++ 子集解释器 + Qt 界面）基础上改造而成：真实工具链追踪两种语言的执行过程，自动把代码里的数据结构画出来，并配套接地式 AI 答疑与可检索的错题本 / 知识库。

> 改造前的原始演示视频：https://disk.pku.edu.cn/link/AA4EFE390A78A14F89ADE0288252FEFB04 （61-演示.mp4，永久有效）
> 改造后的演示步骤见 [docs/demo-guide.md](docs/demo-guide.md)。

## 功能一览

| 作业要求 | 实现 |
| --- | --- |
| ① C++ 与 Python 可视化 | C++：`g++ -g -O0` 编译 + GDB Python 脚本单步追踪；Python：子进程 `sys.settrace` 追踪器。统一执行轨迹契约，逐步回放变量 / 调用栈 / 堆对象 / 程序输出 |
| ② 常见数据结构可视化 | 线性表、链表（单 / 双向 / 循环）、栈、队列、双端队列、循环队列、二叉树 / BST、堆、图（邻接矩阵 / 邻接表）、哈希表（拉链法）。QGraphicsView 自绘布局 + 步骤动画 + PNG 导出 |
| ③ 错题本与 AI 答疑优化 | 错题本 YAML front matter 索引、按知识点 / 错误类型检索、诊断一键收录；AI 答疑改为「接地式」：只基于真实执行轨迹讲解，附本地检索与纯离线兜底 |
| ④ 用户代码中的数据结构 | 三层自动推断：类型名识别（`std::vector`、`heapq` 等）→ 形状启发式（指针链 / 树形 / 矩阵 / 桶链）→ 手动改判兜底 |

## 快速开始

### 环境

- **构建**：Qt 6.10.1（MinGW 版）+ Qt Tools 里的 CMake / Ninja / mingw1310_64。
- **运行用户代码**（可选，缺了会自动降级）：MSYS2 ucrt64 的 `g++`、`gdb`（≥12，内嵌 Python ≥3.10）、Python ≥3.12。
- 追踪脚本与测试驱动只用 Python 标准库（见 `requirements.txt`）。

详见 [docs/environment.md](docs/environment.md)。

### 构建与运行

```bat
scripts\build.bat            :: 或 PowerShell: scripts\build.ps1
build\gui\ds_viz.exe         :: 图形界面
```

脚本会把 Qt 的 MinGW 放到 PATH 最前（ABI 必须匹配），然后 CMake + Ninja 构建全部目标。安装路径不同可用环境变量 `QT_ROOT` / `QT_TOOLS` / `MSYS2_ROOT` 覆盖。

### 测试

```bat
ctest --test-dir build\gui --output-on-failure
```

- `unit`：1254 项断言——结构推断、布局几何、NDJSON 协议、旧轨迹适配、错题本索引、Markdown 渲染、AI 上下文、进程传输、后端工作区。
- `tracer`：76 项检查——三种后端的边界程序（空文件 / 语法错误 / 死循环 / 深递归 / 超大容器 / 循环引用 / 异常 / emoji 输出 / SystemExit）、示例与 plain CPython / 已知答案对照、golden 轨迹回放。工具链缺失时按原因跳过。
- `cli`：35 项检查——ds_run 用法错误（缺值 / 未知选项 / 非法步数超时 / 不可写输出）退出码与 stderr、golden 字节级回放。
- `pyunit`：26 项检查——tracers/ds_common.py 的预算 / 身份注册 / 快照 / diff 纯 Python 单元测试。
- `web_parity`：4849 项比对——JS 移植（infer/layouts）与 C++ 地面真值 layout_dump 逐 fixture 一致（43 个 fixture + 2 个 golden）。
- `web_parity_full`：2120 项比对——Markdown 渲染 / 错题本索引与检索 / AI 上下文与离线讲解 / 语法高亮 / 类视图，JS 移植与 `parity_dump`（C++ 原实现）逐 fixture 一致（34 个 fixture）。
- `web_server`：103 项检查——本地服务的路径穿越 / 体量帽 / 枚举校验 / 串行运行 / 真实运行 / 临时目录清理 / 知识手册 CRUD / 配置掩码 / AI 代理取消（隔离 temp，可并发复跑）。
- `ai_eval`：离线 AI 评测回放（构造评测夹具，非实时录音，见 `tests/ai_eval/`）。

另有Qt-free CLI：`build\gui\ds_run.exe <源文件> [--backend gdb|python|interpreter|golden]`，以及保留可构建的旧解释器 CLI `test_runner.exe`（默认扫描 `examples/interpreter/`，20/20 通过）。

## 使用

1. 打开 `ds_viz`，载入 `examples/` 下的示例（或粘贴自己的代码）。
2. 选择语言（C++ / Python）与后端（自动 / GDB / Python 追踪器 / 内置解释器 / 黄金回放）。
3. **Start** 运行，用滑杆或 ◀ ▶ 逐步回放：左侧代码高亮当前行，右侧面板显示调用栈、变量、堆对象与程序输出，数据结构区按推断结果绘制并随步骤动画。
4. 推断不准时在结构面板**改判**（如把对象组改判为链表 / 图 / 哈希表）。
5. 「解释这一步」触发 AI 答疑；无网络 / 无密钥时自动落到本地检索与离线讲解。
6. 诊断（编译错误 / 运行时错误 / 预算中止）可一键收录进错题本。
7. 结构画面可导出 PNG。

示例与知识点条目一一对应：`examples/cpp/{recursion,vector_growth,bst_insert,list_reverse,simple}.cpp`、`examples/python/{factorial,bst_insert,heap_sort,list_append}.py`。

## 网页前端（与 Qt 桌面全功能对齐）

除 Qt 桌面界面外，`web/` 提供**功能对齐桌面版**的网页实现：深色三栏布局（代码编辑器 | 执行视图 / 数据结构 tabs | 可折叠 AI 侧栏）、
行号 + 红/绿箭头道编辑器、栈帧 / 堆对象 / **类定义**卡片、结构推断与改判、动画开关、诊断横幅 + **一键收录** + 匹配错题跳转、
AI 答疑（在线代理 / 离线讲解 + 知识检索）、工具链与 AI 设置、**知识手册**（双 tab / 树 / 搜索 / 统计推荐 / 全 CRUD / 插图 / 清理）、用户必读与快捷键。
推断 / 布局 / Markdown / 索引 / 检索 / 上下文 / 高亮均为 C++ 原实现的逐行 JS 移植，由 `web_parity` + `web_parity_full` 保证一致。

**服务模式（全功能）**：

```bat
cmake --build build\gui          :: 产出 ds_run / ds_probe
python web\serve.py              :: 默认 127.0.0.1:8765；--port 0 用临时端口
                                 :: 然后浏览器打开 http://127.0.0.1:8765/
```

浏览器内直接运行代码（Ctrl+R）、知识手册写盘、AI 在线答疑、设置保存均在此模式可用。
**AI 密钥只留在服务端**（`config.local.json` / 环境变量 `DS_API_KEY`），由 serve.py 代理转发；
`/api/config`、`/api/probe` 只回 `hasKey`，**浏览器永远收不到密钥本身**。

**静态模式（file:// 双击即用，离线只读子集）**：回放 + 可编辑编辑器 + 离线解释 + 内置知识库快照（`js/kb_bundle.js`）浏览 / 检索 / 接地检索 + 改判 + PNG 导出。
运行 / 写盘 / 在线 AI 在此模式**诚实禁用**并提示改用服务模式；「收录本次错误」改为下载 .md 供手动放入错题本。此模式不发任何网络请求。

> **没有沙箱**：与桌面版一致，网页服务模式运行的代码以当前用户权限真实执行。请不要运行不可信代码。
> 模式矩阵与端点清单见 [web/README.md](web/README.md) 与 [docs/architecture.md](docs/architecture.md)。

实拍截图（服务模式 / file://）：`docs/screenshots/web_kb_dialog.png`、`web_capture_preview.jpg`、`web_settings.jpg`、`web_help.jpg`、`web_file_offline.jpg`、`web_server_run.png`、`web_file_bst.png`。

## 项目结构

```
code_analysis/        分析核心（Qt-free 静态库 ds_core）
  include/            trace_model v2 契约、推断、布局无关的接口
  src/                旧解释器（lexer/parser/executor/…）+ 新基础设施
  src/backends/       gdb_cpp / python_tracer / interpreter / golden 四后端
tracers/              ds_common.py（共享协议/预算/快照）、python_tracer.py、ds_trace.py（GDB 驱动）
ui/                   Qt Widgets 主窗口、代码编辑器、面板
  graphics/           布局算法 + QGraphicsView 场景（自绘，无 WebEngine）
knowledgebook/        知识库 / 错题本 UI、Markdown 渲染、front matter 索引
  KnowledgeBase/      Cpp / Python / 数据结构真实条目
  ErrorNotebook/      按语言与数据结构分类的错题
examples/             cpp / python 演示示例 + interpreter/ 旧解释器回归样本
tests/                unit / tracer / golden / ai_eval / cli / web
web/                  网页全功能前端（index.html + js/ + css/ + 内置示例 + KB 快照）+ 可选 serve.py
tools/ds_run.cpp      Qt-free 轨迹 CLI
tools/layout_dump.cpp 布局地面真值导出器（web_parity 的 C++ 基准）
tools/parity_dump.cpp Markdown/索引/AI/高亮/类视图地面真值导出器（web_parity_full 的 C++ 基准）
scripts/              build.bat / build.ps1 / make_web_samples.py / make_web_kb.py
docs/                 架构 / 环境 / 设计取舍 / AI 使用声明 / 演示指南
third_party/          nlohmann/json（MIT，见 LICENSES/）
```

## 安全与隐私（务必阅读）

- **没有沙箱**：被追踪的代码以当前用户权限真实运行。请不要运行不可信代码。预算护栏（步数 2000 / 墙钟 15 s / 递归深度 200 / 输出 16 MB）只能防失控，不能防恶意。
- 子进程一律以 argv 向量启动，**不经过 shell**；Windows 用 job object 保证孙进程随子进程退出。
- 每次运行使用独立临时工作区 `build/runs/<id>/`，成功即删，失败保留（上限 12 个）供排查。
- 网页本地服务（`web/serve.py`，可选）仅绑 `127.0.0.1`；静态文件限定 `web/` 内、知识手册读写限定 `knowledgebook/{KnowledgeBase,ErrorNotebook}` 内（resolve + commonpath 挡穿越），`/api/run` 有体量帽（256 KB）、语言 / 后端枚举校验（不接受客户端文件路径）、步数 / 超时钳制，运行与写盘串行化；同样**没有沙箱**。
- API 密钥解析顺序：环境变量 `DS_API_KEY` → 已被 gitignore 的 `config.local.json` → 界面输入。**绝不入库**；仓库只带不含凭据的 `config.example.json`。POSIX 下 curl 通过 `--config -` 从 stdin 传头部，密钥不出现在 argv。网页模式的在线 AI 由服务端代理转发，`/api/config` 与 `/api/probe` 只回 `hasKey` / 端点 / 模型，**密钥永不下发浏览器**。
- AI 答疑只会在你点击时，把源代码与执行轨迹摘要发送到你配置的端点（默认 DeepSeek）。离线模式不产生任何网络请求。

## 已知限制

- 内置解释器只覆盖 C++ 子集（无 `#include` / 模板 / STL / `++--`），作为无工具链环境的兜底与黄金回放载体。
- GDB 单步约 14 步/秒，大程序请耐心等待；深递归会在深度 200 处被护栏中止（两种语言一致）。
- 每步快照最多保留最内层 64 个调用帧，更深的帧以「另有 N 层调用未显示」标记。
- 容器元素最多展示 100 个（`truncated` + `totalSize` 标注真实规模）；deque / forward_list 的 `totalSize` 是下界。
- 纯循环链表（无头节点）形状推断会落到对象组，需手动改判。
- GDB 后端的程序输出经文件重定向采集，可能比产生它的语句晚一步出现（缓冲所致）。
- POSIX 进程传输分支已实现但未在本 Windows 开发机上实测。
- 网页查看器的结构标题宽度用 canvas measureText（桌面版用 QFontMetrics），二者字体度量略有差异，只影响场景总宽、不影响单元几何；该差异被刻意排除在 `web_parity` 比对之外。
- 网页 `file://` 模式是离线只读子集（回放 / 编辑 / 离线解释 / KB 快照浏览检索）；运行、知识手册写盘、在线 AI 需服务模式，界面会诚实禁用并提示。
- 类定义卡片（`classViews`）仅内置解释器后端提供；GDB / Python 后端该字段为空，执行视图会诚实说明「该后端不提供类视图」。

详见 [docs/design-tradeoffs.md](docs/design-tradeoffs.md)。

## 第三方资源与 AI 使用声明

- [nlohmann/json](https://github.com/nlohmann/json)：MIT，单头文件置于 `third_party/`，许可证全文见 `LICENSES/nlohmann-json.txt`。
- libstdc++ pretty-printers：随 MSYS2 GCC 分发（GCC Runtime Library Exception），GDB 后端注册后用于 STL 容器展示。
- Qt 6：LGPL/商业许可，动态链接。
- 本项目在 AI 编程助手（Qoder）辅助下完成改造，人工审定设计与代码；所有测试均为真实运行结果，未伪造截图 / 录屏 / 协作记录。详见 [docs/ai-usage.md](docs/ai-usage.md)。

## 许可证

MIT，见 [LICENSE](LICENSE)。