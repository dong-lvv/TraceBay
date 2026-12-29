<p align="center">
  <img src="assets/AppIconTight.png" width="96" height="96" alt="TraceBay Icon" />
</p>

<h1 align="center">TraceBay</h1>

<p align="center">
  专为 macOS 打造的现代化 STM32 嵌入式集成开发环境（Qt 6.8 QML / C++）<br/>
  基于 <b>ARM GCC + CMake + Ninja + OpenOCD + GDB + ST-Link</b> 工具链，原生支持 STM32CubeMX CMake 工程与开放式模板工程
</p>

---

## 核心特性

- **双模式工程支持（STM32CubeMX + 开放式模板库）**
  - 原生兼容 STM32CubeMX 生成的 CMake 工程（自动解析 `CMakePresets.json`、`*.ioc` 芯片型号与 Debug/Release 配置），开箱即编译烧录。
  - 支持自定义本地模板库目录（默认 `~/TraceBay/templates/{f1,f4,f7}`，可在 `设置 → 项目与构建` 中修改），支持 **新建项目（⌘N）**、**导入模板** 以及 **将当前项目保存为模板**。
  - 支持 **一键新建驱动（`+`）**：自动创建 `.c`/`.h` 文件、在 `Drivers` 下浏览或新建子目录，并自动将源文件路径与头文件搜索路径写入 `CMakeLists.txt`。
  - 支持 **外部修改自动同步**：实时监听项目目录与已打开文件变化，自动刷新项目树和未修改标签页（保持滚轮位置），存在未保存修改时弹出冲突提示条保护本地编辑。
  - 支持 **最近打开项目** 快捷直达，项目资源管理器支持完整右键菜单（新建文件/文件夹、重命名、移到废纸篓、复制路径、在访达中显示、在终端打开）。

- **现代化代码编辑器（VS Code 浅色 / 深色双主题）**
  - 完整适配 **VS Code Light Modern** 与 **Dark Modern** 双配色及 macOS 原生深浅色窗口标题栏。
  - 支持 **实时编译器错误检查**：编辑 C/C++ 代码时自动调用 `arm-none-eabi-gcc` 检查语法与类型错误，用红/黄波浪线标注并支持悬停诊断气泡与问题面板一键跳转。
  - 支持 C / C++ / CMake / ARM 汇编 / 链接脚本语法高亮、智能缩进、括号自动闭合与匹配高亮、上下文代码补全（`⌃Space`，含 `#include` 头文件与全量驱动符号补全）、**函数形参列表实时提示（`⇧⌘Space`）**，并自动记忆每个已打开文件的滚轮与光标位置。
  - 支持 **`⌘/Ctrl + 点击` 或 `F12` 转到定义 / 打开头文件**、右键编辑菜单、以及主界面左右/上下分栏自由拉伸与过窄自动折叠。
  - 支持 **全局搜索（`⇧⌘F`）**，按文件名或文件内容快速检索（支持区分大小写、全词匹配、正则表达式）。

- **一键编译、烧录与在线断点调试**
  - 自动解析编译错误/警告与 **Flash / RAM 占用百分比**，通过 OpenOCD 一键烧录校验并复位运行。
  - 内置 **OpenOCD + `arm-none-eabi-gdb` (GDB/MI)** 调试器：编辑器行号槽点击设置断点，支持继续、暂停、单步跳过/进入/跳出、复位、实时 CPU 寄存器视图（HEX/DEC 切换与变更高亮）、监视表达式、局部变量、调用栈与 GDB 控制台。

- **实用嵌入式分析工具**
  - **内置完整系统终端（`⌃\``）**：基于 macOS PTY 与内嵌 `libvterm` 引擎，底部面板原生集成真实 `zsh` 终端，支持 256/TrueColor 彩色、中文宽字符与输入法、`vim`/`htop`/`less`/`gdb` 交互界面、3000 行历史回看、鼠标选区与右键菜单，自动继承工具链 `PATH` 并定位到当前项目根目录。
  - **反汇编与符号分析器（`⇧⌘D`）**：基于 `arm-none-eabi-objdump` / `arm-none-eabi-nm`，支持符号体积排行、Flash/RAM 内存段分布、C 源码混排反汇编、分支函数追踪与源码行一键跳转、导出 `.lst`，并可在编辑器中右键任意函数直接查看反汇编。
  - **内置串口调试助手（`⇧⌘M`）**：独立窗口，原生 macOS 串口通信，支持自定义波特率、数据位/校验位/停止位/流控、文本与 HEX 收发、时间戳、定时发送、快捷指令与日志导出。
  - **Homebrew 工具链管理与 ST-Link Target 检测**：底部状态栏实时状态灯检测 `brew`、`cmake`、`ninja`、`gcc`、`openocd`、`stlink`，支持版本查看、自定义路径、一键 Homebrew 安装与 `st-info --probe` 芯片识别。

---

## 快速安装（macOS Apple Silicon）

1. 前往本仓库 [Releases v1.3](https://github.com/dong-lvv/TraceBay/releases/tag/v1.3) 下载 **`TraceBay-1.3-macOS-arm64.dmg`**。
2. 双击打开 `.dmg`，将 **`TraceBay.app`** 拖入 **`Applications`** 文件夹即可。
3. 首次打开若 macOS 提示“无法验证开发者”，请在访达中右键点击 `TraceBay.app` → **打开**，或在终端执行：
   ```bash
   xattr -cr /Applications/TraceBay.app
   ```

### 嵌入式编译与烧录工具链

TraceBay 内置工具链检测与一键安装窗口（点击底部状态栏对应指示灯，或打开 `设置 → 编译环境`），也可以通过 Homebrew 手动安装：

```bash
brew install cmake ninja open-ocd stlink
brew install --cask gcc-arm-embedded
```
