# 环境与工具链

## 已验证矩阵（开发机）

| 组件 | 版本 / 位置 | 用途 |
| --- | --- | --- |
| Qt | 6.10.1 `C:/Qt/6.10.1/mingw_64` | GUI 框架；其 `bin` 必须在运行 PATH 最前 |
| MinGW（构建） | Qt Tools `mingw1310_64`（GCC 13.1） | 编译本项目，ABI 与 Qt 库匹配 |
| CMake / Ninja | Qt Tools `CMake_64` / `Ninja` | 构建系统 |
| MSYS2 ucrt64 | `C:/msys64/ucrt64/bin` | 运行**用户代码**：g++、GDB 16.3、Python 3.12.11 |
| Python（追踪/测试） | ≥3.12，仅标准库 | `tracers/*.py`、`tests/tracer/*.py` |

> 构建用的 MinGW 与运行用户代码的 ucrt64 工具链是两套：前者必须匹配 Qt ABI，
> 后者由 `ToolchainConfig` 独立解析，互不干扰。

## 安装

1. Qt 在线安装器：Qt 6.10.x MinGW 版 + Qt Tools（CMake、Ninja、MinGW 13.1）。
2. MSYS2：`pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-gdb mingw-w64-ucrt-x86_64-python`。
3. 路径不同请设 `QT_ROOT` / `QT_TOOLS` / `MSYS2_ROOT`（构建脚本），或在
   `config.local.json` / 环境变量里直接指定工具路径。

## 构建

```bat
scripts\build.bat
```

等价于（PATH 前置 Qt 各 bin 后）：

```bat
cmake -G Ninja -DCMAKE_PREFIX_PATH=C:/Qt/6.10.1/mingw_64 -S . -B build/gui
cmake --build build/gui
```

目标：`ds_viz`（GUI）、`ds_run`（轨迹 CLI）、`ds_tests`（单元）、`ai_eval`、`test_runner`（旧解释器 CLI）。

## 运行

```bat
build\gui\ds_viz.exe
```

**直接从资源管理器双击也可以**——前提是 Qt 的 `bin` 在系统 PATH 里；否则用脚本启动或手动前置：

```bat
set PATH=C:\Qt\6.10.1\mingw_64\bin;%PATH%
```

缺 Qt DLL 时进程会以 127（0xC0000135）退出且无任何输出——这是 PATH 问题，不是程序 bug。

## 工具解析顺序（ToolchainConfig）

对 g++ / gdb / python 各自：

1. `config.local.json` 的 `gxx` / `gdb` / `python`（复制 `config.example.json` 创建，已 gitignore）；
2. 环境变量 `DS_GXX` / `DS_GDB` / `DS_PYTHON`；
3. 已知目录：`C:/msys64/ucrt64/bin`、`C:/msys64/mingw64/bin`、`C:/Qt/Tools/mingw1310_64/bin`（python 另探 `C:/Python313`、`C:/Python312`）；
4. PATH 上的裸名。

每个候选都真实启动探测；**GDB 额外要求内嵌 Python ≥3.10 且接受 `-x script.py`**——
Qt 自带的 GDB 11.2 两条都不满足，会被自动跳过。解析结果与不可用原因显示在「工具链设置」对话框。

后端可用性：缺 g++/gdb → GDB 后端不可用；缺 Python → Python 追踪器不可用；
内置解释器与黄金回放永远可用（解释器仅 C++ 子集）。`auto` 按语言择优。

## AI 密钥

优先级：`DS_API_KEY` → `config.local.json` 的 `apiKey` → 界面输入。
端点 / 模型：`DS_API_ENDPOINT` / `DS_API_MODEL` 或同文件字段，默认 DeepSeek（`deepseek-chat`）。
仓库不含任何真实凭据；`config.local.json` 与 `runs/`、`build/` 均已 gitignore。

## 测试

```bat
ctest --test-dir build/gui --output-on-failure
python tests/tracer/run_tracer_tests.py --ds-run build/gui/ds_run.exe   :: 单独跑追踪驱动
build\gui\test_runner.exe -q                                            :: 旧解释器回归（20/20）
```

`tracer` 测试约 100 s（GDB 单步慢）；无工具链时相应小节按原因跳过，解释器与 golden 小节始终运行。

## 故障排查

| 症状 | 原因 / 处理 |
| --- | --- |
| exe 启动即退、码 127 | Qt `bin` 不在 PATH 最前 |
| 「未找到 gdb」但装了 GDB | 内嵌 Python 太旧或不支持 `-x`；装 ucrt64 GDB ≥12 |
| Python 后端报缺少追踪脚本 | `tracers/` 不在仓库根（工作区根靠 `code_analysis/`+`README.md` 识别） |
| 中文诊断乱码（旧版） | 已修复：追踪器显式 UTF-8 输出；若仍出现，检查是否用了改造前的脚本 |
| C++ 输出比代码晚一步 | inferior stdout 经文件缓冲，见 design-tradeoffs |
| 深递归被中止 | 深度 200 护栏，两种语言一致；属预期行为 |