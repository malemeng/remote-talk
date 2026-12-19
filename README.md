# Remote Talk

用一只 Google Chromecast Remote 控制 Windows 上的编程对话。按住麦克风键说话，松开后核对文字，再长按 OK 发送。可以切换项目、浏览已有对话，也可以只用离线听写。

**[下载 Windows x64 完整包](https://github.com/malemeng/remote-talk/releases/download/v0.3.1/RemoteTalk-v0.3.1-win-x64-full.zip)**　·　[发布记录与校验值](https://github.com/malemeng/remote-talk/releases/tag/v0.3.1)　·　[组件说明](docs/COMPONENTS.md)

## 兼容范围

在 Windows 11 x64 上验证。仅匹配已配对的蓝牙设备 `18D1:9450`、修订号 `0110` 和 ATV Voice v1。支持 Codex 桌面版、Antigravity 2.x 桌面版、Qoder 和 DeepSeek Harness 的前台窗口。项目与对话切换仅在 Codex 和 Antigravity 桌面版启用。多个同型号接口并存时会停止连接，以免操作错设备。

## 打开

从 GitHub Releases 下载完整包，解压到普通本地目录后双击 `RemoteTalk.exe`。主程序免安装、无需管理员权限，不会设置开机启动。可选驱动或服务需要使用者单独授权。关闭窗口会收进系统托盘。点窗口左下角的「退出」或托盘右键菜单里的「退出」可完全结束程序。

首次使用建议从「安全检测」开始。测试时间最多 90 秒，按提示短按方向环、OK 和返回键，再按住麦克风键说一句话。可以不按顺序。下排的主页、YouTube 和 Netflix 可以选测，不计入六键进度。这里只显示收音帧数、音量峰值和按键反馈，不运行快捷键，不上传、不保存音频。检测结束会暂停，点「恢复」进入使用模式。检测窗口外，操作系统对实体键本身的响应仍可能发生。

实测的 18D1:9450 A0（固件 26.2）的方向键与 OK 依赖已经安装并运行的 `10RemoteHubKeyTap` 服务。请保留补键组件，退出 10RemoteHub 主程序即可。Remote Talk 检查服务身份并连接它的本机回环端口，只为目标遥控器请求按键，过滤电量和语音通知。不会启动系统跟踪、安装驱动、修改蓝牙设置或保存报文。仅有标准 HID 时仍会尝试读键，但这批遥控器可能收不到普通键。窗口显示“补键服务已连接”后，可在 Remote Talk 自身窗口按方向键，确认显示键名，此时不执行快捷键。

10RemoteHub 和此程序会用到同一个蓝牙语音服务。10RemoteHub 主程序运行期间 Remote Talk 会待机。如果需要换回来，先退出 Remote Talk，再启动 10RemoteHub。不要删除 Windows 蓝牙配对。旧遥控器的驱动、配置和固件无需改动。

### 首次安装与虚拟声卡

打开「组件」查看虚拟声卡、补键服务和随附文件是否可用。两者都就绪时无需重装。点「打开组件目录」可找到原包、解压好的 VB-CABLE 驱动和 10RemoteHub 安装包。程序不会自动执行安装。安装完成后点「重新检测」。

**VB-CABLE 是 VB-Audio 的捐赠软件**，来自 [www.vb-cable.com](https://www.vb-cable.com/)，欢迎[支持作者或购买许可](https://shop.vb-audio.com/en/win-apps/11-vb-cable.html)。仅使用虚拟声卡时，可单独使用标准驱动包。若需补键服务，请先阅读[安装的影响和卸载方法](docs/COMPONENTS.md)。上游安装程序会启用系统级蓝牙完整数据诊断，也会配置防火墙规则和其他组件。

## 选项目和切对话

短按遥控器上的小房子（主页键），松开后等约 0.8 秒打开当前应用的项目列表。按上、下选择，短按 OK 确认，按返回取消。程序不移动已有对话，也不需要鼠标点击侧栏。项目列表里的 OK 用于确认项目，不会触发长按发送。只有能确认焦点在选择器上时才会发送回车。若窗口已切换或 45 秒内未继续选择，重新打开项目列表。

在 Codex 的已有对话中，如果短按主页没有出现列表，可**长按主页 0.72 秒后松开**。它会先按 `Ctrl+N` 打开新对话，再调出项目列表。这个动作不会发送当前草稿。Antigravity 选中项目后在该项目开始新对话。长按主页和短按主页在 Antigravity 中使用同一个项目入口。

| 操作 | 遥控器 | Codex 默认组合键 | Antigravity 2.x 默认组合键 |
| --- | --- | --- | --- |
| 打开项目列表 | 主页 | Ctrl+Alt+Shift+O | Ctrl+Shift+K |
| 上一条已有对话 | YouTube 或主页 → 左 | Ctrl+Alt+[ | Alt+↑ |
| 下一条已有对话 | Netflix 或主页 → 右 | Ctrl+Alt+] | Alt+↓ |

对话切换跟随应用的侧栏顺序，可能切到同一项目的另一条对话。组合操作时先短按并松开主页，再在 0.8 秒内按下左或右，松开方向键后完成切换。支持同时上报两颗键的设备也能按住主页再按方向键。单按 YouTube 或 Netflix 无需等待。程序不启动两个视频应用。原有左右方向键单独使用时仍移动焦点。

在 **项目与对话 → 修改组合键** 中先选应用，然后点目标框并按你在对应应用里设置的组合键，保存。也可以点「恢复默认」后保存。这里不会改写 Codex 或 Antigravity 自身的设置。只有手动保存时才将这三组键值写到 `%LOCALAPPDATA%\RemoteTalk\shortcuts.ini`，两个应用独立保存。

Antigravity 支持按住说话、方向键、选择、返回和发送。仅在找不到对话输入框时尝试 Antigravity 的原生聚焦键 `Ctrl+L`，仍需确认可编辑区域。Codex 听写模式依赖已运行的 Codex 桌面全局听写快捷键；其他应用也可以选择 Windows 本地听写。网页版和单独的 IDE 进程不在此适配范围。

快捷键参考 [Codex 桌面命令](https://learn.chatgpt.com/docs/reference/commands)、[Antigravity 快捷键](https://antigravity.google/docs/cheatsheet/)和[Antigravity 项目选择](https://antigravity.google/docs/search/)。Codex 26.1212.4238.0 的上一项和下一项采用侧栏导航命令 previousThread 和 nextThread。自定义快捷键时应与当前应用保持一致。

## 在编程窗口操作

麦克风键按住时自动尝试定位**当前前台编程窗口**的输入框，松开结束。不会因为说完就发消息。支持的程序进程名和输入框特征见 [controls.cpp](src/controls.cpp)。如果识别不到，手动点一次目标对话框，按 `Ctrl+Alt+F8`，将这个输入框的位置记到内存里。位置仅对当前应用、本次运行有效。界面布局改变后可重新记忆。程序只对识别到的可编辑控件请求焦点，不会盲点屏幕坐标。托盘菜单可清空记忆。

| 遥控器 | 短按 | 按住至少 0.72 秒后松开 |
| --- | --- | --- |
| OK | 聚焦或选择可识别的选项，无选项时聚焦输入框 | 重新聚焦输入框，发送一次 Enter |
| 上 / 下 | 在可识别的单选项之间移动焦点，无选项时发送方向键 | Page Up / Page Down |
| 左 / 右 | Shift+Tab / Tab | 输入框内撤销 / 重做 |
| 返回 | 回到输入框 | Esc，可能停止当前任务 |

按键映射可单独关掉。程序不映射电源和音量，不安装拦截系统键的驱动。长按 OK 使用目标应用的 Enter 行为，如该应用设置了 Enter 换行，将按该设置执行。需要人工确认的敏感操作仍由用户决定。程序不会自动跳转应用或自动处理授权弹窗。

## 语音方式

- **Codex 听写**为默认模式。根据已验证的 `globalDictationHold` 设置按住 `Ctrl+M`，向已安装的 VB-CABLE 播放端 `CABLE Input` 写入 16 kHz 单声道音频。等待尾音送达后松开快捷键。请在听写软件中选择 `CABLE Output (VB-Audio Virtual Cable)` 作为录音输入。选择「系统默认」仅在默认录音端点正好是 CABLE Output 时适用。此程序不更改 Windows 默认音频路由。听写软件按照其自身服务设置处理语音。
- **本地听写**使用 Windows 已安装的中文或英语桌面语音包，在内存中处理。没有网络请求，也不用虚拟声卡。识别结果只在焦点仍指向目标输入框时填入，界面还会保留最近一次转写，点击「复制」才修改剪贴板。
- **小米 MiMo**默认关闭。只在用户选择云端方式、填入匹配区域的专属密钥并确认后启用。松开麦克风键后才向所选小米官方 HTTPS 端点提交本次内存 WAV，模型为 `mimo-v2.5-asr`。窗口或输入框不再匹配时取消提交。只发音频，不发屏幕、对话文字、文件、设备地址或其他程序的密钥。已经发出的请求不能撤回。是否保存密钥由你选择。不要把密钥发到聊天里。
- **只发送到虚拟声卡**可让用户自己控制其他语音软件，不触发听写快捷键。

MiMo 个人 Token Plan 文档列出 ASR，但同时限制适用的编程工具和调用方式。本程序没有获得套餐适用性或个人额度验证。仅在自己确认服务方允许时选择相应的套餐地区，使用 `tp-` 或 `ttp-` 专属密钥。普通 `sk-` 密钥须明确选择按量付费，可能产生单独费用。不同服务不会自动回退、切换区域或重试。参见[套餐规则](https://mimo.mi.com/docs/zh-CN/tokenplan/Token%20Plan/subscription)和[转写协议](https://mimo.mi.com/docs/zh-CN/quick-start/usage-guide/audio/Speech-Recognition)。

### 记住 MiMo 密钥

在「语音输入 → 识别方式 → 小米 MiMo」选择服务区域，输入密钥并勾选「记住密钥」，确认云端语音授权后启用。以后打开同一区域时，密钥框留空即可复用；仍需本人确认启用云端模式。输入新密钥并保持勾选可更新，点击「删除已保存」可删除当前区域的本地副本，不会撤销服务商签发的密钥。

密钥使用 [Windows DPAPI](https://learn.microsoft.com/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata) 以当前用户范围加密，文件保存在 `%LOCALAPPDATA%\RemoteTalk\mimo-*.dpapi`。密钥不写进快捷键配置，也不会打包。相同 Windows 用户身份下运行的其他程序仍可能解密，不要在共享账户保存。选择本地听写或 Codex 听写不会调用 MiMo。

## 构建和验证

在项目目录运行 `build.cmd`，需要 Visual Studio 2022 C++ x64 工具链与 Windows 10/11 SDK（含 C++/WinRT），输出为 `dist/RemoteTalk.exe` 和随附许可。编译使用静态 VC 运行库，无需 Node、Python 或额外安装语音模型。仅持久化主动保存的快捷键与可选的加密密钥，不保存按键记录或转写历史。

- `build.cmd test` 用临时合成密钥验证加密保存、重载、更新、区域隔离和删除，运行合成语音、ADPCM、协议、按键、组合键编辑框、双键松开顺序、项目选择防误触、输入框过滤、MiMo WAV 和 JSON 校验。检查本机 VB-CABLE 能否以指定格式打开，不播放声音、不调用收费接口。
- `build.cmd check` 编译本地诊断程序。`build\check.exe --inspect` 只核对目标设备的蓝牙特征，不订阅音频。`--guided` 仅用于本人主动启动的实机检测，运行前先退出其他遥控器程序。检测项目按键和双键操作可用 `build\check.exe --navigation`，只订阅按键并显示计数，不向应用发出快捷键。仅验证方向环与返回键可用 `build\check.exe --keys`，点确认后才读取按键，不订阅语音，不发快捷键。
- `dist\RemoteTalk.exe --paused` 在暂停状态启动。使用 `--render` 可在 build 目录生成界面样例，不连接设备。该样例用于检查布局，不反映实际连接状态。

### 完整包

`build.cmd stage` 会将新程序放到 `build\stage`，无需覆盖正在使用的版本。在干净的 Git 工作区运行 `package.ps1` 可按固定清单生成完整版。详见[打包说明](docs/PACKAGING.md)。GitHub 自动提供的 Source code 只包含源码，首次使用请下载带 `full` 的 ZIP。

## 参考

蓝牙协议的行为参考 [10RemoteHub v1.1.3](https://github.com/yizhixiaoheigou/10RemoteHub/tree/v1.1.3/v1/crates) 的 ATV Voice 会话和 Windows BLE 适配逻辑，许可见 [10RemoteHub-LICENSE](docs/10RemoteHub-LICENSE.txt)。本项目直接使用 Windows 蓝牙、HID、WASAPI 和 UI Automation 接口。原生读键和语音可以独立运行。部分设备的普通按键适配还使用 10RemoteHub 已有的补键服务，连接协议见 [KeyTap](https://github.com/yizhixiaoheigou/10RemoteHub/blob/v1.1.2/v1/crates/hal-windows/src/keytap.rs)。A0 固件 26.2 的八字节按键格式参考[同型号 Windows 实测](https://github.com/zfdang/remote-buddy/blob/main/docs/g9n9n-cross-platform-probe-analysis.md)。
