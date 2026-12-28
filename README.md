# notepad2md

> 基于 Notepad2 二次开发的 Markdown 编辑器 —— 单文件 exe、实时预览、零运行时依赖。

**项目主页**：<https://github.com/SorenBoot/notepad2md>
**问题反馈**：<https://github.com/SorenBoot/notepad2md/issues>

![界面截图](screenshot.png)

---

## 这是什么

notepad2md 是 [Notepad2 4.2.25](https://www.flos-freeware.ch/) 的二次开发版本，在完整保留
原版全部编辑能力的前提下，加入了：

- Markdown 和 HTML 实时预览
- 多标签编辑，可从 Windows 资源管理器打开文件并定位已有标签
- 打开时智能识别编码（UTF-8 / GBK / Big5 / Shift-JIS / EUC-KR），`F8` 可重选
- JSON / XML / SQL / INI / TOML 格式化与校验
- 日志语法高亮
- 双击选词、全文同词高亮
- 文本整理工具：命名风格、简繁、全半角、Unicode 规范化、过滤行
- 编码 / 解码工具：URL、Base64、Unicode 转义、十六进制、乱码修复、哈希摘要
- Markdown 写作工具：表格对齐、目录、复制为富文本、导出 HTML
- 状态栏字数统计、光标处字符信息、换行符不统一提示
- 一键运行当前文件（输出显示在预览窗格）
- 简体中文界面

> 本项目遵循 Notepad2 的 BSD 3-Clause 许可证。
> 原始代码版权归 Florian Balmer (2004–2011)，本项目新增部分的版权归 SorenBoot (2025–2026)。
> 详见 [LICENSE](LICENSE) 与 [LICENSE-THIRD-PARTY/](LICENSE-THIRD-PARTY/)。

## 特性

### Markdown 预览

- **实时预览** —— 左右分栏，边打边看（`Ctrl+Alt+M` 开关）
- 可拖动分隔条调整两栏宽度，双击复位，比例自动记忆
- 输入连续时合并刷新，不闪屏
- 支持 GFM：表格、任务列表、删除线、脚注、围栏代码块
- 代码块带语言标签与「复制」按钮
- 链接用系统浏览器打开，HTML 标签被转义，不执行脚本

### HTML 预览

打开 `.html` 或 `.htm` 文件时自动显示预览。修改源码后无需保存，右侧会直接更新。用 `Ctrl+Alt+M` 切换当前标签的预览，不影响其他标签。

- 支持内联 CSS、本地样式表和图片。相对路径按当前文件所在目录解析，另存到其他目录后按新位置加载。
- 使用 Windows 自带的 MSHTML（Trident）显示静态页面，不执行网页脚本，也不向页面开放编辑器接口。现代浏览器的部分布局和交互效果无法预览。
- Markdown 仍按 Markdown 渲染，文中的 HTML 标签仍会转义。大纲和深色预览只用于 Markdown，不改写 HTML 的样式。

### Windows 集成

在「设置 → Windows 集成」中按需勾选，点「确定」后生效。首次启动不注册，取消勾选可移除本程序添加的项目。只写当前用户的注册表，不改变默认应用。

- **打开方式**：将 notepad2md 列为 `.md`、`.markdown`、`.mdown`、`.mkd`、`.txt`、`.html` 和 `.htm` 的候选应用。
- **文件右键菜单**：为文件添加「用 notepad2md 编辑」。在 Windows 11 上可从「显示更多选项」查找。
- **新建**：添加「Markdown 文档」。如果已有同名注册项或 `.md` 新建模板，程序会保留原配置并撤销本次注册更改。
- **打开文件**：「重用已有窗口」让新文件进入已有窗口；「文件已打开时，切换到原标签」保留该标签中未保存的修改和撤销记录。两项沿用原来的「重用窗口」和「单文件实例」设置，可独立开关。

移动便携版 EXE 前，先取消资源管理器中的集成项，再从新位置重新启用。

### 格式化 / 压缩 / 校验

顶层「格式」菜单三项：**格式化**（`Ctrl+Alt+F`）、**压缩**（`Ctrl+Alt+Shift+F`）、**校验**（`Ctrl+Alt+V`）。

- 支持：**JSON / JSONC / JSON5 / JSON Lines**、**XML / HTML**、**SQL**、**INI / TOML / .env**
- 按当前文件的语法方案自动选择；拿不准时按内容嗅探
- 只重排空白，不改任何内容
- 有选区只处理选区
- 行尾沿用文件原有风格；缩进跟随当前 Tab 设置
- 出错时原文一个字节都不动，弹窗给出「第几行第几列」
- 格式化超大文件会提示，**不影响打开和编辑**

### 日志语法高亮

`.log` / `.logfile`，以及无扩展名的 `messages` / `syslog` / `dmesg` 等日志文件，自动着色：

- 日期时间（`2024-01-01 10:00:00` / ISO / 毫秒 / 时区 / 月份缩写）
- 四档级别配色：FATAL（深红加粗）、ERROR（红）、WARN（橙）、INFO（绿）、DEBUG/TRACE（灰）
  —— 含 `INFO` / `inf` / `[INFO]` / `[INF]` 等缩写与包裹写法
- 数字与 IP:端口、引号字符串、`key=value` 的键、`//` 与 `#` 注释、`(Foo.java:42)` 位置
- 堆栈缩进原样不动

### 同词高亮

- 双击选中一个词，全文相同的词立即高亮（`Ctrl+Alt+W` 开关，默认开）
- 不依赖语法方案 —— 普通纯文本、日志、代码一视同仁（Plain Text Mode 除外）
- 只高亮完整独立的词（`alphabet` 里的 `alpha` 不涂）

### 文本转换

「编辑」菜单下的文本整理命令，都是**有选区只处理选区、没选区处理整篇**：

- **命名风格**：`camelCase` / `PascalCase` / `snake_case` / `kebab-case` / `CONSTANT_CASE`。
  能识别缩写边界（`HTTPServer` → `http_server`、`getHTTPResponse2Code` →
  `get_http_response2_code`），`__init__` 这类首尾下划线原样保留
- **全角 / 半角**互转、**简体 / 繁体**互转
- **Unicode 规范化**：NFC / NFD / NFKC / NFKD（处理组合字符与兼容字符）
- **时间戳 ↔ 日期**互转
- **中英文之间加空格**、**标点转中文** / **标点转英文**
- **删除不可见字符**（零宽空格、方向控制符、软连字符等）、
  **不换行空格与全角空格转普通空格**
- **过滤行**（`Ctrl+Alt+G`）：按文本或正则保留 / 删除匹配行，可区分大小写

### 编码 / 解码

「编辑 → 编码 / 解码」：

| 工具 | 说明 |
|---|---|
| URL 编码 / 解码 | 「组件」只转义非保留字符（`Ctrl+Shift+E`）；「完整网址」保留 `:/?&=` 等分隔符；解码是 `Ctrl+Shift+R` |
| Base64 | UTF-8 / ANSI（GBK）/ URL 安全编码，以及解码 |
| Unicode 转义 | `\uXXXX`（JS）、`\u{...}`（ES6）、`\U`（Python）、`&#x..;`（HTML），也可一次反转义所有形式；BMP 以外的字符（如 😀）输出 `\U0001F600` |
| HTML 实体 | 编码（只转必要字符或全量）/ 解码 |
| C 转义 | 转义 `Ctrl+Alt+E` / 反转义 `Ctrl+Alt+R` |
| 十六进制 | 文本 → 十六进制、十六进制 → 文本，可选 UTF-8 / ANSI / UTF-16LE |
| 修复乱码 | 指定「被当成什么编码」和「实际编码」，下方实时预览结果 |
| 计算摘要 | MD5 / SHA1 / SHA256，可选按哪种字节形式计算，每项可单独复制 |
| 下一个无效 UTF-8 字节 | 从光标处向后跳到并选中第一个非法字节 |

### Markdown 写作工具

「Markdown」菜单：

- **对齐表格**（`Ctrl+Alt+A`）：光标在表格内时，把各列宽度补齐对齐
- **CSV/TSV 转表格**：把选中的表格数据转成 Markdown 表格（按首行自动判断 Tab / 分号 / 逗号，
  支持引号包裹的字段，单元格内的换行转成 `<br>`）
- **列表自动续写**：在列表项末尾回车时自动接上下一项（代码块内不生效）
- **插入 / 更新目录**：文档里已经有目录时就地刷新，没有则插到光标所在行的上方（前后空行隔开）
- **复制为富文本**（`Ctrl+Shift+3`）：粘到 Word / 邮件里保留标题、列表、表格
- **导出 HTML**：另存为独立的 HTML 文件
- **深色预览**：预览窗格切换深色配色
- **粘贴为链接**：剪贴板是网址时，把选中的文字包成 `[文字](网址)`；
  没选中文字就插入一对空括号并把光标停在中间
- **粘贴图片**：把剪贴板里的图片存到文档旁的 `assets/`，并插入相对路径链接

### 状态栏与字符信息

- **字数统计**（默认开，可关）：显示整篇的「字 / 字符」数；有选区时显示选区的，
  选区内含数字时追加 Σ / 平均 / 个数
- **光标处字符信息**：码位（如 `U+4E2D`）、字符名或字符本身、UTF-8 字节；
  当前编码不是 Unicode 时再给出该编码下的字节
- **换行符不统一**会在状态栏提示，点一下可一键统一成当前风格
- **标记不可见字符**（默认开）：零宽空格、方向控制符等用红色小方框标出（只对 UTF-8 文档）
- 文本特别大时会跳过字数统计，显示「文本过大，未统计」，不影响编辑

### 运行当前文件

- `Ctrl+Shift+Enter` 直接跑当前文件，输出显示在预览窗格里（不弹黑窗）（`F5` 仍是原版的「重新载入」）
- 按扩展名选命令：`.py` / `.pyw` 用 python，`.js` / `.mjs` / `.ts` 用 node，
  `.bat` / `.cmd` 用 cmd，`.ps1` 用 powershell，`.csproj` / `.sln` 用 `dotnet run`
- 可在 exe 同目录的 `runcmd.ini` 的 `[runcmd]` 节里按扩展名覆盖
- 命令变量：`%FILE%` `%DIR%` `%NAME%` `%EXT%`

### Markdown 大纲

侧栏列出全部标题，点击跳转，随编辑实时更新（`Ctrl+Alt+L` 开关）。

### 编码处理

- **打开时智能识别编码**（默认开，可在「编码」菜单关掉）：内容是合法 UTF-8 就按 UTF-8
  打开，否则尝试猜 GBK / Big5 / Shift-JIS / EUC-KR，都不像就按系统 ANSI 代码页打开；
  置信度低时状态栏编码后面会加 `?`，提醒你必要时按 `F8` 重新载入
- 编码转换、内存分配或底层范围无法安全完成时会明确提示，原文件保持不变
- 打开不对时，`F8` 按别的编码重新载入，对话框里会预选一个猜测的编码（GBK / Big5 / Shift-JIS / EUC-KR 等）
- 也可直接重新载入（`Ctrl+Shift+A` / `Ctrl+Shift+O` / `Ctrl+Shift+F` / `Shift+F8`）
- `F9` 选择保存时使用的编码

### 大文件与纯文本模式

- 项目不设置人为文件大小上限；实际可打开大小仍受系统内存、编码转换能力和 Scintilla 2.24 的 32 位文档位置限制
- 文件超过 1 GiB 时，打开前会询问用户；取消则不打开，继续则以 **Plain Text Mode（纯文本模式）** 打开
- 纯文本模式关闭语法高亮、Markdown 和 HTML 预览、Markdown 分析、大纲、同词高亮和部分昂贵的全文分析
- 纯文本模式仍保留查看、滚动、搜索与替换、编辑、撤销与重做、复制与粘贴、保存与另存为，以及实际能够安全完成的编码操作
- 某些超过约 2 GiB 的 UTF-8 文档无法装入当前版本，这是 Scintilla 文档长度的技术限制；失败时会明确提示，原文件不会被修改
- 多 GiB 文档首次编辑或大范围移动光标时仍可能明显卡顿；超长单行文本和大文件内存占用也受当前 Scintilla 文档模型限制

### 编辑能力（继承自 Notepad2）

- Scintilla 语法高亮（完整保留原版全部快捷键）
- 代码折叠、列选择、正则查找替换
- 窗口置顶（`Alt+T`）

### 界面语言

简体中文与英文两套界面打包在同一 exe 内，按系统区域自动切换。

### 其它

- 帮助菜单 →「检查更新...」：查一下有没有新版本，有就给出发布说明并开浏览器到下载页（只检查，不自动安装；自动使用系统代理或 `HTTPS_PROXY` 环境变量）
- 零运行时依赖 —— 只依赖 Windows 系统 DLL（Win7 起全部自带）

## 系统要求

| 项目 | 要求 |
|---|---|
| 操作系统 | Windows 7 SP1 / 8 / 8.1 / 10 / 11 |
| 架构 | x86 与 x64 均可 |
| 运行时 | **无** |

各版本改动见 [CHANGELOG.md](CHANGELOG.md)。

## 获取与编译

### 方式一：下载编译好的版本

前往 [Releases](https://github.com/SorenBoot/notepad2md/releases) 页面下载最新版本。

### 方式二：自行编译

需要 **MinGW-w64**。推荐便携版 [w64devkit](https://github.com/skeeto/w64devkit)（解压即用）。

```
build\build.bat          双击即可编译，无需 make
```

或：

```bash
cd build
make                    # Release x64
make clean
```

产物输出到 `bin\notepad2md.exe`。工具链路径等细节见 `build\build.bat` 顶部的注释。

## 许可证

本项目沿用上游 Notepad2 的 **BSD 3-Clause** 许可证（见 [LICENSE](LICENSE)）：

- 原始 Notepad2 代码：Copyright (c) 2004-2011 **Florian Balmer**
- 本项目新增代码：Copyright (c) 2025-2026 **SorenBoot**

第三方组件许可证见 [LICENSE-THIRD-PARTY/](LICENSE-THIRD-PARTY/)。

## 致谢

- [Florian Balmer](https://www.flos-freeware.ch/) —— Notepad2 原作者
- [Neil Hodgson](https://www.scintilla.org/) —— Scintilla
- [Martin Mitas](https://github.com/mity) —— md4c

---

*notepad2md 是非官方的二次开发项目，与 Notepad2 原作者无关联。*
