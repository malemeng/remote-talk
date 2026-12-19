# Remote Talk 组件与许可

解压完整 ZIP 后，主程序旁边的 `components` 目录提供两项独立的可选组件。Remote Talk 的「组件」页可以查看本机状态、重新检测、打开目录。打开目录不会运行安装程序。请只使用来源可信、校验通过的文件。

## VB-CABLE 标准版

**VB-CABLE 是 VB-Audio 的捐赠软件**，来源为 [www.vb-cable.com](https://www.vb-cable.com/) 和 [VB-Audio 官方下载页](https://vb-audio.com/Cable/)。欢迎[捐赠或购买许可](https://shop.vb-audio.com/en/win-apps/11-vb-cable.html)支持作者。专业使用或组织部署请先核对[分发与授权条款](https://vb-audio.com/Services/licensing.htm)。

VB-CABLE is a donationware, all participations are welcome. Origin: www.vb-cable.com.

- 随附 `VBCABLE_Driver_Pack45.zip` 为未修改的标准版原包，和 10RemoteHub 1.1.2 Windows 版所用的包一致。另有 `VB-CABLE` 目录，里面是该 ZIP 完整解压后的文件，可直接使用。仅提供这一个版本，不含 A+B、C+D 等付费产品。
- 只用 Windows 本地听写或 MiMo 时无需安装虚拟声卡。若已安装 10RemoteHub，请先点「组件 → 重新检测」，确认是否已有可用端点，避免重复安装。
- 如果要用 Codex 全局听写，并且没有 VB-CABLE，请查看 `VB-CABLE/readme.txt`，核对 `VB-CABLE/VBCABLE_Setup_x64.exe` 的数字签名。决定安装时在 Windows 中手动以管理员身份运行该官方程序，确认安装提示。不要单独复制安装器或只在压缩包预览中运行它。安装可能改变默认设备或需要重启。安全保护拦截时应停止并核验来源。
- 安装后，Remote Talk 负责将声音发到播放端 `CABLE Input`。听写软件应从录音端 `CABLE Output` 读取。请优先只改听写应用的麦克风；改 Windows 默认录音设备会影响其他软件。
- 要移除驱动，请按官方说明重新运行同一个安装器，选择移除。其他使用该虚拟声卡的应用也会受影响。

## 10RemoteHub 补键服务

**`10RemoteHub-1.1.2-win-x64-Setup.exe` 是完整的上游软件安装程序**，来源为[官方 v1.1.2 发布页](https://github.com/yizhixiaoheigou/10RemoteHub/releases/tag/v1.1.2)。选用这一版是为了匹配已验证的补键接口。安装包由上游提供，未签名。请核对发布方和 SHA-256，不要关闭系统的安全保护。

- 只有在 Windows 不上报遥控器普通按键时才需要考虑补键。已在用该服务时无需安装。它与 Remote Talk 一起使用时，保留 `10RemoteHubKeyTap` 服务并从托盘退出 10RemoteHub 主程序。
- **安装影响**包括安装后台服务、虚拟声卡、添加局域网防火墙规则，及启用系统级蓝牙完整数据诊断。这会让有管理员权限的程序能读取其他蓝牙设备的数据，包括蓝牙键盘输入。若接有特定 `0416:0602` 接收器，还可能改变该接收器驱动。安装前请阅读[上游安装说明](https://github.com/yizhixiaoheigou/10RemoteHub/blob/v1.1.2/v1/apps/desktop/src-tauri/nsis/install-notice.txt)。不要把这个安装程序当作只安装单个驱动的工具。
- 如接受上述影响，单独打开上游安装程序，由使用者本人确认各项系统授权，按其要求重启 Windows。若不接受可以跳过；部分设备可能仅语音可用。
- 通过上游的通用设置移除补键组件，或卸载 10RemoteHub，可停止相关服务。VB-CABLE 可能仍保留，需要单独管理。

Remote Talk 使用系统蓝牙，不替换蓝牙适配器驱动。补键通道只连接本机已经运行的指定服务，要求服务匹配目标遥控器连接，接收后只处理本型号对应的按键通道。程序不会自行打开系统跟踪。

## 校验和源码

完整包内 `SHA256SUMS.txt` 列出各个文件的摘要。随附软件的原始许可证、第三方声明和对应源码分别放在 `licenses` 和 `source` 中。VB-CABLE 保留在官方二进制发行形式，许可按原包说明执行。第三方软件的版权和许可均归各自权利人所有。
