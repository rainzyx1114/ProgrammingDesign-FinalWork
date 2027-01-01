// Help dialog ("用户必读") ported from ui/mainwindow.cpp showHelpDialog,
// extended with the web-specific shortcuts and the two-mode feature matrix.
(function (global) {
"use strict";
const DS = global.DS;

const HELP_HTML =
    "<h2>欢迎使用 码上搞定pro（网页版）</h2><hr>" +
    "<p>1. 本产品由码上搞定队开发。网页版与 Qt 桌面版功能对齐。</p>" +
    "<p>2. 支持 C++ 与 Python 两种语言。C++ 走真实 g++ + GDB，Python 走 sys.settrace；" +
    "没有工具链时可用内置解释器。「执行视图」显示栈帧/堆对象/类定义的表格，" +
    "「数据结构」页自动推断并绘制代码中的容器与链表/树等结构。</p>" +
    "<p>3. 红色箭头代表当前正在执行的语句，绿色箭头代表接下来要执行的语句，红色 ! 标记诊断行。" +
    "可以用步进按键或拖动进度条，也可以点击播放自动连续回放；播放时可暂停、调速，末步可重新播放。</p>" +
    "<p>4. 注意语义：停在第 N 行时，快照反映的是<b>第 N 行执行前</b>的状态。</p>" +
    "<p>5. 错题本支持自定义错题类型和知识库查询，可通过可见按钮或右键新建、重命名、移动和删除；" +
    "诊断横幅可一键「收录本次错误」，并给出匹配的错题条目按钮。</p>" +
    "<p>6. 快捷键：<kbd>Ctrl+R</kbd> 运行 / <kbd>Ctrl+F</kbd> 首步 / <kbd>Ctrl+P</kbd> 上一步 / " +
    "<kbd>Ctrl+N</kbd> 下一步 / <kbd>Ctrl+L</kbd> 末步 / <kbd>Ctrl+K</kbd> 知识手册 / " +
    "<kbd>Ctrl+J</kbd> 工具链与 AI 设置；另有 <kbd>←</kbd>/<kbd>→</kbd>/<kbd>空格</kbd> 步进、" +
    "<kbd>Home</kbd>/<kbd>End</kbd> 首末步。</p>" +
    "<p>7. AI 答疑：配置密钥后运行代码会自动首次分析，可追问；「解释这一步」在无密钥时" +
    "给出基于真实执行轨迹的离线讲解 + 知识库检索。密钥只保存在服务端 " +
    "config.local.json（gitignore）或环境变量 DS_API_KEY，浏览器不会接触密钥。</p>" +
    "<p>8. 两种打开方式：<br>" +
    "· <b>服务模式</b>（python web/serve.py 后访问 http://127.0.0.1:8765）：全功能——运行代码、" +
    "知识手册增删改、AI 在线分析、设置工具链。<br>" +
    "· <b>file:// 直开</b>：离线只读子集——回放内置示例/拖入 trace、编辑代码（不能运行）、" +
    "离线解释、浏览/检索知识库快照；写盘与联网功能诚实禁用。</p>" +
    "<p>9. 安全提示：你的代码以你自己的权限在本机运行，<b>没有沙箱</b>，请不要运行不可信代码。" +
    "服务仅绑定 127.0.0.1。</p>" +
    "<p><a href='https://github.com/rainzyx1114/ProgrammingDesign-FinalWork' target='_blank' rel='noopener'>GitHub 仓库</a></p>";

function open() {
    document.getElementById("helpBody").innerHTML = HELP_HTML;
    DS.ui.openDialog(document.getElementById("helpOverlay"),
        { initialFocus: "[data-close='helpOverlay'].primary" });
}

function init() {
    const overlay = document.getElementById("helpOverlay");
    document.getElementById("helpBtn").addEventListener("click", open);
    for (const btn of document.querySelectorAll("[data-close='helpOverlay']"))
        btn.addEventListener("click", () => DS.ui.closeDialog(overlay));
    overlay.addEventListener("click", (e) => {
        if (e.target === overlay) DS.ui.closeDialog(overlay);
    });
}

global.DS.help = { init, open };
})(typeof globalThis !== "undefined" ? globalThis : this);