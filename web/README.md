# 网页前端（web/）——与 Qt 桌面全功能对齐

纯前端、无构建、无 CDN、无第三方依赖。推断 / 布局 / Markdown / 错题本索引 / 检索 / AI 上下文 /
语法高亮均为 C++ 原实现的逐行 JS 移植（classic script + `window.DS` 命名空间），
由 ctest `web_parity`（4849 项）与 `web_parity_full`（2120 项）对 C++ 地面真值逐 fixture 比对。

## 模式矩阵

| 功能 | 服务模式 `http://127.0.0.1` | 静态模式 `file://` |
| --- | --- | --- |
| 回放（滑杆 / ←→ / Space / Home / End / Ctrl+F/P/N/L） | ✅ | ✅ |
| 代码编辑器（可编辑、语法高亮、行号 + 红/绿箭头道、诊断红 !、字号/字色） | ✅ | ✅（运行禁用） |
| 运行代码 Ctrl+R（语言 / 后端 / 步数 / 超时） | ✅ | ⛔ 诚实禁用 + 提示 |
| 执行视图（事件/函数徽章、栈帧卡、堆对象橙卡、类定义绿卡、stdout） | ✅ | ✅（类视图仅解释器 trace 有） |
| 数据结构 tab（推断 / 改判 / 解释 / 置信横幅 / 缩放平移 / 适配 / 动画开关 / PNG） | ✅ | ✅ |
| 诊断横幅 + 一键收录 + 匹配错题跳转 | ✅ 写盘 | ✅ 收录改为下载 .md |
| AI 侧栏（模式切换 / 折叠轨 / 气泡 / 发送 / 停止 / 解释这一步） | ✅ 在线代理 + 离线 | ✅ 仅离线 + 检索 |
| 知识手册 Ctrl+K（树 / 搜索 / 统计 / 元数据 / 浏览勾选） | ✅ | ✅ 只读快照 |
| 知识手册 CRUD / 插图 / 清理 / 保存 | ✅ | ⛔ 禁用 + 提示 |
| 设置 Ctrl+J（工具链路径 / 重新探测 / API Key / 端点 / 模型） | ✅ 写 config.local.json | ⛔ 只读展示 |
| 用户必读 / 快捷键 / 状态条 | ✅ | ✅ |
| 内置示例 + 打开 / 拖入 trace JSON | ✅ | ✅ |
| examples/ 源码载入（服务枚举） | ✅ | ⛔ |

`file://` 下浏览器以 CORS 拦截 ES module 与本地 fetch，因此用 classic script + FileReader——刻意设计。
离线知识快照由 `scripts/make_web_kb.py` 生成 `js/kb_bundle.js`（entries + 被引用图片 base64 + 分类目录）；
编辑 knowledgebook 后需重新生成。

## 启动

```bat
cmake --build build\gui          :: 产出 ds_run.exe / ds_probe.exe
python web\serve.py              :: 默认 127.0.0.1:8765
python web\serve.py --port 0     :: 临时端口，向 stderr 打印 listening on 127.0.0.1:PORT
python web\serve.py --ds-run path --ds-probe path
```

浏览器打开 `http://127.0.0.1:<port>/`。服务仅用 Python 标准库。
直接双击 `index.html` 则进入离线只读子集，不发任何网络请求。

## 服务端点（仅标准库，仅 127.0.0.1）

| 端点 | 说明 |
| --- | --- |
| `GET /api/health` | ok / version / hasKey / ai{endpoint,model} / availability（probe 缓存）/ dsRunAvailable / dsProbeAvailable |
| `GET /api/probe` | 经 `ds_probe status` 重新探测：availability{gdbCpp,pythonTracer,interpreter,golden,gdbWhy,pythonWhy} + toolchain 路径 + ai 掩码 |
| `GET/POST /api/config` | GET 掩码（hasKey/endpoint/model/路径，**无 key**）；POST 白名单字段写 `config.local.json`（apiKey 写_only） |
| `POST /api/run` | {source,language,backend,steps,timeout} → {exitCode,trace,stderr}；trace 含可选 `classViews` |
| `GET /api/examples`、`GET /api/example?rel=` | 枚举 / 读取 `examples/` 源码供编辑器载入 |
| `GET /api/kb/list` | {files:[{relPath,text}], images:[rel], dirs:[rel]}（含空分类目录） |
| `GET /api/kb/read?rel=`、`GET /api/kb/image?rel=` | 读 md / 读图片字节（仅 IMAGE_EXTS） |
| `POST /api/kb/save` / `create-item` / `create-category` / `rename` / `move` / `delete` | 写操作，KB_LOCK 串行；move 含图片改名去重 + 重写 md 引用 + syncErrorTypes |
| `POST /api/kb/insert-image` / `clean-images` | base64 上传（4 MB 帽）/ 清理未引用图片（dryRun 预览） |
| `POST /api/ai`、`POST /api/ai/cancel` | 服务端持钥转发 DeepSeek（非流式）；jobId + cancel 关 socket 真取消；无键 503 诚实提示离线 |

所有 KB 路径经 `safe_kb_rel`：限定 `knowledgebook/{KnowledgeBase,ErrorNotebook}`，resolve + commonpath
挡 `..` / 编码穿越 / 符号链接逃逸；体量帽 256 KB 请求 / 1 MB 单文件 / 8 MB list / 4 MB 图片。

## 安全边界（务必阅读）

- **没有沙箱。** 与桌面版一致，被运行的代码以**当前用户权限**真实执行。服务只是给 ds_run 包了一层
  HTTP，不增加任何隔离。**请不要运行不可信代码。**
- 服务**仅绑 `127.0.0.1`**，不对外网开放；无 CORS 头，`file://` 模式永不探活。
- 静态 GET 限定 `web/` 内；KB 读写限定两个 subroot；均挡路径穿越，无目录列表。
- 子进程以 **argv 向量**启动（**绝不经过 shell**）；运行 `Semaphore(1)` 串行，等待超 10 s 返回 503，
  子进程超时 504；源码写入一次性临时目录，finally 清理。
- **密钥永不下发浏览器**：只存服务端 `config.local.json`（gitignore）/ env `DS_API_KEY`；
  `/api/config`、`/api/probe`、`/api/health` 只回 `hasKey`。在线 AI 由服务端代理转发。
- `file://` 的写盘 / 联网功能诚实禁用并提示；收录改为下载 .md，不假装能写。

## 正确性：与 C++ 的一致性

- `js/model.js` / `infer.js` / `layouts.js` ← `trace_json.cpp` / `structure_infer.cpp` / `layouts.cpp`；
  地面真值 `tools/layout_dump.cpp`，ctest `web_parity`。
- `js/markdown.js` / `notebook.js` / `retrieval.js` / `aicontext.js` / `highlight.js` ←
  `markdownparser.cpp` / `notebook_index.cpp` / `ai_retrieval.cpp` / `ai_context_builder.cpp` / `code_highlighter.cpp`；
  地面真值 `tools/parity_dump.cpp`，ctest `web_parity_full`（34 fixture：sanitization 攻击串、front matter
  全半角 / CRLF / 死链、CJK 检索、空 trace / 越界 step、两语言高亮、继承 / vtable 类视图）。
- 浮点 eps 1e-6；字符串 / HTML / span / 顺序精确；CJK bigram 与 UTF-8 截断按字节。
- 唯一刻意排除项：结构**标题宽度**（Qt QFontMetrics vs JS canvas measureText），只影响场景总宽。
- `classViews` 为 trace JSON 的**可选 additive 字段**：仅解释器后端非空，空时省略该键 → golden 字节不变。

## 文件

```
index.html          页面骨架（深色三栏 + 对话框）+ 有序 <script>
css/style.css       深色 VS-Code 主题
js/model.js         契约常量 + trace 归一
js/infer.js         结构推断 + 角色标注移植
js/layouts.js       布局几何移植
js/scene.js         SVG 渲染 + 缩放/平移/动画
js/highlight.js     C++/Python 语法高亮移植
js/markdown.js      Markdown → HTML 移植（含 sanitization）
js/notebook.js      front matter / 索引 / search / matchErrors 移植
js/retrieval.js     TF-IDF 余弦检索移植
js/aicontext.js     接地上下文 + 离线讲解移植
js/editor.js        可编辑编辑器 + 行号/箭头道 + 字体对话框
js/execview.js      执行视图卡片（栈帧/堆对象/类定义）
js/ai.js            AI 侧栏（在线代理 / 离线 / 取消 / 五段卡）
js/kb.js            知识手册对话框（树/搜索/统计/CRUD/收录）
js/settings.js      设置对话框（掩码 + 探测 + 保存）
js/help.js          用户必读
js/server.js        http(s) 探活 + /api/run + examples
js/app.js           编排：状态 / 导航 / 诊断 / 改判 / PNG / 快捷键 / splitter
js/kb_bundle.js     离线知识快照（make_web_kb.py 生成）
js/samples/*.js     真实录制的内置示例
serve.py            可选本地服务（仅标准库）
```