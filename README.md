# 码上搞定 Pro

**让 C++ / Python 的真实执行过程，变成可播放、可交互的数据结构课。**

PKU 程序设计实习课程大作业（码上搞定队）。项目在既有 C++ 子集解释器与 Qt 界面基础上，加入真实工具链追踪、自动结构推断、双前端回放、接地式 AI 答疑和可检索知识手册。

[![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C)](https://isocpp.org/)
[![Qt 6.10.1](https://img.shields.io/badge/Qt-6.10.1-41CD52)](https://www.qt.io/)
[![Python 3.12+](https://img.shields.io/badge/Python-3.12%2B-3776AB)](https://www.python.org/)
[![本地 CTest 8/8](https://img.shields.io/badge/%E6%9C%AC%E5%9C%B0_CTest-8%2F8_%E9%80%9A%E8%BF%87-2EA44F)](#测试与真实结果)

![码上搞定 Pro 深色工作台：Python 列表追踪、自动播放控件与数据结构场景](docs/screenshots/web_workbench.png)

[快速开始](#快速开始) · [最小示例](#最小端到端示例) · [核心设计](#课程知识与核心设计) · [功能展示](#功能展示) · [测试结果](#测试与真实结果) · [演示指南](docs/demo-guide.md)

## 为什么做这个项目

指针、引用、栈帧和堆对象的变化发生在程序运行过程中，静态源码却很难把这些关系呈现出来；课堂演示中连续点击“下一步”也容易打断讲解。普通标量指针的调试包装若全部画入结构画布，还会干扰对链表、树和容器本身的观察。

项目面向：

- 正在学习指针、容器、链表、树、递归和运行时内存的学生；
- 需要连续演示程序状态、结构变化和典型错误的教师；
- 希望脱离完整 IDE，也能回放轨迹、查阅知识点和整理错题的学习者。

## 已交付能力

| 能力 | 当前实现 |
| --- | --- |
| 真实执行追踪 | C++ 使用 `g++ -g -O0` 与 GDB Python 驱动；Python 使用 `sys.settrace`。统一输出 trace v2，保留步骤、栈帧、变量、对象、引用、输出和诊断 |
| 自动结构推断 | 类型名识别 → 形状启发式 → 角色标注，覆盖数组、链表、栈、队列、树、堆、图、矩阵、哈希表等；支持手动改判 |
| 自动播放 | Web 与 Qt 均支持播放、暂停、继续、0.5× / 1× / 1.5× / 2× 调速和末步重播；手动步进与快捷键保留 |
| 聚焦程序结构 | 展示投影只隐藏明确的独立标量指针包装；普通用户对象、节点字段、容器元素、未知对象和被引用目标保留，执行视图信息不删减 |
| 现代深色场景 | 220ms OutCubic 可打断增量动画；统一驱动位置、透明度、轻微上浮、值变化强调、边和标题，支持 reduced-motion |
| 可靠 PNG 导出 | 固定点击时步骤、完整场景 bounds、2 倍、白底和浅色可读配色，不受手动缩放或平移视口影响 |
| 双前端 | Qt Widgets 桌面端与无构建、无 CDN 的 Web 前端共享轨迹契约；Web 支持本地服务模式和 `file://` 离线回放 |
| 接地式 AI 与知识手册 | AI 上下文来自真实轨迹；本地 TF-IDF 检索与离线讲解兜底；知识库和错题本支持检索、收录及分类管理 |

## 快速开始

### 1. 环境与依赖

- **构建桌面端**：Qt 6.10.1 MinGW、Qt Tools 中的 CMake / Ninja / MinGW 13.1。
- **运行用户 C++ 代码**：可选 MSYS2 ucrt64 的 `g++` 与 GDB；GDB 需要内嵌 Python ≥3.10。
- **运行用户 Python 代码及本地 Web 服务**：Python ≥3.12，仅使用标准库。
- **Web / C++ 一致性测试**：Node.js；普通 Web 使用不需要 npm、构建工具或网络 CDN。
- 没有真实编译器和调试器时，仍可使用内置 C++ 子集解释器或 golden 轨迹回放。

安装路径与工具链探测规则见 [docs/environment.md](docs/environment.md)。

### 2. 构建并启动 Qt 桌面端

在仓库根目录的 CMD 中执行：

```bat
scripts\build.bat
set "PATH=C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;%PATH%"
build\gui\ds_viz.exe
```

`build.bat` 使用 `setlocal`，不会永久修改系统 PATH；直接启动 GUI 前需在当前终端配置真实 Qt runtime。安装位置不同可通过 `QT_ROOT`、`QT_TOOLS`、`MSYS2_ROOT` 调整构建路径。PowerShell 用户也可运行 `scripts\build.ps1`。

### 3. 启动 Web 前端

**服务模式：完整功能**

```bat
python web\serve.py
```

浏览器打开 `http://127.0.0.1:8765/`。此模式支持运行代码、知识手册写盘、设置保存和服务端 AI 代理。

**静态模式：离线只读子集**

直接双击 [web/index.html](web/index.html)。支持内置轨迹回放、自动播放、编辑源码、离线解释、知识快照浏览检索、改判和 PNG 导出；运行、写盘和在线 AI 会诚实禁用。此模式不探活、不发起 API 请求。

> **安全提示：没有沙箱。** 桌面端和 Web 服务会以当前用户权限真实执行被追踪代码，请不要运行不可信代码。AI 密钥只保存在服务端环境变量或已被 gitignore 的 `config.local.json`，浏览器只接收 `hasKey`，不会收到密钥。

## 最小端到端示例

示例文件：[examples/python/list_append.py](examples/python/list_append.py)。

```python
nums = []
for i in range(5):
    nums.append(i * i)

total = sum(nums)
print("nums =", nums)
print("total =", total)
```

在 GUI 或 Web 服务模式中载入该文件，选择 Python 与自动后端并运行，然后点击“播放”。结构画布显示 `nums` 列表及 `head` / `tail` 角色；普通局部变量仍在“执行视图”中完整显示。程序结束时输出为：

```text
nums = [0, 1, 4, 9, 16]
total = 30
```

也可用 Qt-free CLI 复现：

```bat
build\gui\ds_run.exe examples\python\list_append.py --backend python --out build\list_append_trace.json
```

本轮实跑结果为 `backend=python_tracer steps=18 diagnostics=0`，轨迹中的累计 stdout 与上述两行完全一致。

**无真实工具链的评阅路径：**

```bat
build\gui\ds_run.exe examples\cpp\simple.cpp --backend interpreter --out build\interpreter_trace.json
build\gui\ds_run.exe --backend golden --golden tests\golden\list_append.python.json --out build\golden_trace.json
```

也可以在界面后端中选择“内置解释器”或“黄金回放”。内置解释器只支持 C++ 子集，不会假装能够执行 Python。

## 课程知识与核心设计

### 从源码到场景

```text
C++ / Python 源码
    → GDB / sys.settrace / 内置解释器 / golden 后端
    → NDJSON 收集与 trace v2
    → 结构推断与角色标注
    → 完整分组 groupStep
    → 展示投影 scene projection
    → 确定性布局
    → Qt QGraphicsView / Web SVG
    → 自动播放与 PNG 导出
```

核心追踪、协议和推断位于 Qt-free 的 `ds_core`，GUI、CLI、测试与 Web 地面真值工具复用同一实现。Web 在浏览器中重跑同序的推断、投影和布局，不新增另一套轨迹契约。详细模块边界见 [docs/architecture.md](docs/architecture.md)。

### 数据结构与算法选择

- **统一对象模型**：对象使用稳定逻辑 ID，元素值区分标量与引用，边保留来源、目标和类别；遍历使用 visited set 防止循环引用导致无限递归。
- **确定性布局**：数组用网格、链表用节点与边、树用不相交子树带、图用圆形或矩阵、哈希表用桶链。布局是纯函数，便于无显示器回归。
- **展示与执行数据分离**：投影在完整推断和分组之后运行，只过滤“普通 Object 组、单根、指针类型、唯一 `*` 字段、严格标量值、无额外结构语义且未被其他对象引用”的包装。不会按类型名包含 `int` 等宽泛规则误删用户对象。
- **检索与索引**：知识条目使用 front matter 建索引；检索采用 ASCII 词与 CJK bigram、标题加权和 TF-IDF 余弦相似度，离线也能工作。

展示投影在已有分组结果上额外扫描对象和引用，时间开销约为 `O(objects + references)`，可见 ID 与隐藏 ID 集合使用 `O(objects)` 额外空间。它不修改原始 trace，因此执行视图、AI 上下文和诊断仍读取完整数据。

### 播放与动画状态机

| 速度 | 每步间隔 |
| --- | ---: |
| 0.5× | 1800ms |
| 1×（默认） | 900ms |
| 1.5× | 600ms |
| 2× | 450ms |

每端最多只有一个待发计时器；自动 tick 复用手动步骤的完整更新链，不等待动画结束，也不排队补步。播放从当前步继续，到末步自然停止，末步按钮变为“重新播放”。首步、前后步、末步、滑杆、键盘步进、加载、运行、改判和导出会暂停；切换视图、缩放和平移不会暂停。

播放控制只保存布尔状态、速度、计时器和轨迹代次等常量状态，额外空间为 `O(1)`。Web 用轨迹代次使旧回调失效，Qt 使用 single-shot `QTimer`。两端动画均由一个 220ms OutCubic progress 驱动；新步骤到来时先收尾旧动画。reduced-motion 或关闭“动画”只取消补间和临时强调，不禁止用户主动开启的自动播放。

### 双端一致性与导出

`layout_dump` 与 `parity_dump` 从 C++ 原实现导出地面真值，Node 测试逐 fixture 比对 Web 移植。原 groups、对象角色和布局几何断言保持不变，展示投影作为独立输出比较。

PNG 导出不复制深色屏幕视口：Web 克隆收尾后的 SVG 并应用独立浅色样式；Qt 仅在同步 `scene.render` 期间切换 item 的导出绘制状态。空投影不可导出，隐藏标量、遗留半透明节点和手动视口裁切不会进入图片。

## 功能展示

### 自动播放工作台

[web_workbench.png](docs/screenshots/web_workbench.png) 是 1440×900 的真实 HTTP 服务模式截图：内置 `Python · list.append（tracer）` 示例，第 11/18 步，包含播放与速度控件、列表场景、源码高亮和 AI 侧栏。按[最小示例](#最小端到端示例)即可复现。

### 知识手册

![当前版本知识手册：Python 列表与元组条目](docs/screenshots/web_kb_dialog.png)

知识手册提供知识库 / 错题本双分类、标题过滤、全文检索、统计推荐和 Markdown 内容展示；服务模式支持 CRUD 与插图，静态模式使用内置快照。

### Qt 白底 PNG 导出

![Qt 实际导出的四元素列表 PNG](docs/screenshots/qt_list_export.png)

该图来自真实 Qt 导出，尺寸 656×324。屏幕保持深色主题，图片仍为完整、白底、浅色界面可读的 2 倍场景；Web 对应文件名为 `ds_step_N.png`，Qt 默认文件名为 `structure.png`。

更多链表、BST、递归、异常与无工具链演示步骤见 [docs/demo-guide.md](docs/demo-guide.md)。本 README 不编造当前版本视频地址；[改造前的历史演示](https://disk.pku.edu.cn/link/AA4EFE390A78A14F89ADE0288252FEFB04)仅作背景材料，可用性以网盘平台为准。

## 测试与真实结果

### 自动回归

测试日期：**2027-01-01**。环境：Windows 11（10.0.26300）、Qt 6.10.1、构建用 GCC 13.1.0、测试 / 追踪用 Python 3.12.11、Node.js 24.17.0、GDB 16.3。

实际执行：

```bat
scripts\build.bat
ctest --test-dir build\gui --output-on-failure
build\gui\test_runner.exe -q
```

若新终端找不到 `ctest` 或 Qt DLL，先将 `C:\Qt\Tools\CMake_64\bin`、Qt `bin` 和匹配 MinGW `bin` 加入当前 PATH；这不是测试失败。

构建输出为 `Build OK.`，CTest 结果为 **8/8 通过、0 失败，总耗时 159.73 秒**：

| CTest 项目 | 最终结果 | 覆盖内容 |
| --- | --- | --- |
| `ai_eval` | 10/10 通过 | 构造轨迹与响应夹具的成功、追问、401、超时、畸形 JSON 和幻觉探测；不是实时 API 录音 |
| `unit` | 1297 检查，0 失败 | 推断、布局、展示投影、协议、适配、知识索引、Markdown、AI 上下文与进程设施 |
| `web_parity` | 6771 检查，0 失败，46 fixtures | 推断、分组、角色、展示投影和布局几何的 C++ / JS 一致性 |
| `web_parity_full` | 2120 检查，0 失败，34 fixtures | Markdown、知识索引、检索、AI 上下文、离线讲解、高亮和类视图 |
| `tracer` | 76 检查，0 失败 | 三种真实后端边界、已知答案、异常、预算、循环引用和 golden 回放 |
| `cli` | 35 检查，0 失败 | 参数错误、退出码、stderr、输出路径和 golden 回放 |
| `pyunit` | 26 检查，0 失败 | Python 共享追踪设施的预算、身份、快照与 diff |
| `web_server` | 103 检查，0 失败 | 路径穿越、体量帽、枚举、串行运行、KB CRUD、配置掩码和 AI 取消 |

独立旧解释器回归输出：**20/20 tests passed**。本轮工具链可用，因此 `tracer` 的 interpreter、Python 和 GDB 小节均实际运行；没有把跳过项写成通过。

### 实机验证矩阵

| 范围 | 实际结果 |
| --- | --- |
| Web HTTP 播放 | 9 项状态检查通过：播放、暂停、继续、四档速度、末步停止、重播及计时器打断 |
| Web 键盘与视口 | 现有 9 组键盘步进均暂停并落到正确步骤；手动缩放 / 平移后继续保持视角 |
| Web 投影与改判 | 独立标量包装隐藏；被引用目标、普通 struct、Node、容器和 Unknown 保留；改判后恢复；执行视图 locals 完整 |
| Web PNG | 实测 `ds_step_4.png` 为 804×324，文件名与步骤一致，完整场景、白底和浅色单元通过 |
| Web `file://` | 无 XHR / fetch、无控制台错误，回放与播放可用，运行按钮禁用，能力提示保持 |
| Web 响应式 | 已检查 1440×900、1280×720、768px 和 375×812；播放控件不挤压滑杆，无页面横向滚动，移动触控目标为 44px |
| Qt 核心播放 | `list_append.py` 实跑 18 步；播放、末步重播、用户步进暂停、2× 推进和暂停保持通过；2× 实测约 450ms / 步 |
| Qt 场景与 PNG | 数据结构场景可见；真实导出 656×324、白底、完整四元素列表、浅色可读 |
| Qt 播放中快捷键 | 通过：有效导航状态下 Ctrl+N/P/F/L 均立即暂停并落到正确步骤，等待 600ms 不补步；首末步原有禁用边界保持不变 |
| Qt reduced-motion / 150% Qt 缩放 | 通过：`DS_REDUCE_MOTION=1`、`QT_SCALE_FACTOR=1.5` 下真实 C++ 自动后端生成 12 步轨迹；播放 1.1 秒后到第 1 步，暂停后等待 600ms 不补步；未进行逐帧视觉闪烁分析 |
| Qt 操作系统级 DPI | **未测**：150% 结果来自 `QT_SCALE_FACTOR=1.5`，不冒充操作系统级 125% / 150% DPI 验证 |
| Web reduced-motion / 关闭动画后的播放 | 通过：正常动画对照在第 2–8 步可检测；两种无动画模式均在 1.3 秒后推进到第 1 步，无活动补间、透明度或强调残留 |
| 在线 DeepSeek 请求 | **未测**：AI 自动回归使用构造夹具，不冒充真实在线调用 |

截图均为当前真实应用捕获或真实 PNG 导出，未使用生成图替代界面。

## 安全、隐私与已知限制

- **没有沙箱**：预算护栏只能限制失控运行，不能隔离恶意程序。本地 Web 服务仅绑定 `127.0.0.1`，子进程以 argv 向量启动且不经过 shell。
- 在线 AI 只在用户主动提问、解释，或已启用 AI 深度分析且配置密钥后运行代码时发送源码与轨迹摘要；标准离线模式不产生 AI 网络请求。仓库只包含不含凭据的 [config.example.json](config.example.json)。
- 内置解释器只覆盖 C++ 子集，不包含完整预处理、模板和 STL。
- 每步最多保留最内层 64 个调用帧；容器元素最多展示 100 个，并以 `truncated` 和 `totalSize` 标注。
- 纯循环链表等启发式盲区可能落为对象组，需要手动改判。
- GDB 后端的 inferior stdout 经文件重定向采集，可能因缓冲比对应语句晚一步出现。
- POSIX 进程传输分支已实现，但未在本 Windows 开发机实测。
- Web 的结构标题宽度使用 canvas `measureText`，Qt 使用 `QFontMetrics`；差异只影响场景总宽，不影响单元几何。
- `file://` 是离线只读子集；运行、知识手册写盘和在线 AI 需要服务模式。
- `classViews` 仅内置解释器后端提供；其他后端会明确说明没有类视图。

后续优先事项是补全操作系统级 125% / 150% DPI、Qt reduced-motion 逐帧视觉检查，并在非 Windows 平台验证进程传输。更多取舍见 [docs/design-tradeoffs.md](docs/design-tradeoffs.md)。

## 项目结构

```text
code_analysis/          Qt-free 追踪、协议、推断、AI 与旧解释器核心
tracers/                Python 追踪器、GDB 驱动和共享快照设施
ui/                     Qt Widgets 主窗口与图形场景
  graphics/             布局、展示投影、场景构建与动画
knowledgebook/          知识库、错题本、Markdown 和索引
examples/               C++ / Python / 内置解释器示例
tests/                  unit、tracer、golden、CLI、AI 与 Web 测试
web/                    无构建 Web 前端、可选 serve.py 和说明
tools/                  ds_run、layout_dump、parity_dump 等 CLI
scripts/                构建与 Web 示例 / 知识快照生成脚本
docs/                   架构、环境、演示、截图和 AI 使用声明
third_party/            nlohmann/json 及许可证
```

## 来源与 AI 使用声明

- **使用工具**：Qoder AI 编程助手。
- **参与环节**：需求梳理、方案比较、Web / Qt 代码与测试实现、缺陷定位、实机验证辅助和文档起草。
- **本人完成的设计、修改与判断**：确定真实后端与双前端范围、深色交互方向、自动播放语义、标量过滤边界、交付约束与验收标准；审定实施计划和关键代码，保留原始 trace、执行数据、安全边界与既有快捷键。
- **验证方法**：实际构建并运行 CTest、旧解释器、CLI 示例、浏览器双模式与 Qt 实机检查；将未可靠复核项明确标为未测，不使用构建结果代替 UI 验证。
- **代表性案例**：自动播放为什么放在应用编排层、为什么只过滤严格标量包装、深色界面如何仍导出白底 PNG，见 [docs/ai-usage.md](docs/ai-usage.md)。

外部资源与复用范围：

- [nlohmann/json](https://github.com/nlohmann/json)：MIT，单头文件位于 `third_party/`，许可证见 `LICENSES/`。
- Qt 6：动态链接，遵循所选 Qt 许可；QGraphicsView 场景为项目自绘，未引入 WebEngine。
- libstdc++ pretty-printers：随 MSYS2 GCC 分发，GDB 后端注册使用，未复制进仓库。
- 项目基于课程既有的 C++ 子集解释器与 Qt 界面改造；当前仓库没有可核验的上游 URL，因此不补写或猜测原项目链接。

完整声明见 [docs/ai-usage.md](docs/ai-usage.md)。

## 许可证

MIT，见 [LICENSE](LICENSE)。
