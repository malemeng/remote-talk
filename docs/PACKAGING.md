# Windows x64 完整版打包

本仓库保存 Remote Talk 源码、单元测试、构建入口和文档。二进制交付物发布在 [Releases](https://github.com/malemeng/remote-talk/releases)。工作区中的运行配置、个人密钥、BLE 地址、音频、测试日志和临时调试程序不属于发行内容。

## 构建主程序

准备 Git、Visual Studio 2022 的 C++ 桌面工作负载以及 Windows 10/11 SDK（含 C++/WinRT）。在项目目录运行 `build.cmd` 生成主程序，或运行 `build.cmd stage` 输出到 `build\stage`。仅构建 Remote Talk 无需第三方安装程序。

## 准备原始组件

脚本默认从仓库中的 `vendor` 目录读入以下原文件。它们也可以从已发布的完整包中的 `components` 和 `source` 目录取得。脚本不会下载或执行这些安装程序。

| 文件 | 来源 |
|---|---|
| `VBCABLE_Driver_Pack45.zip` | VB-Audio 标准 VB-CABLE Pack 45。可使用上游 10RemoteHub 1.1.2 的 `vbcable` 目录附带的原包，见 [VB-Audio 官网](https://vb-audio.com/Cable/)和[分发条款](https://vb-audio.com/Services/licensing.htm)。 |
| `10RemoteHub-1.1.2-win-x64-Setup.exe` | [10RemoteHub 1.1.2 官方发布页](https://github.com/yizhixiaoheigou/10RemoteHub/releases/tag/v1.1.2)。使用此版是为了匹配已验证的补键服务协议。 |
| `10RemoteHub-source-1.1.2.zip` | [官方源码快照](https://codeload.github.com/yizhixiaoheigou/10RemoteHub/zip/9c1417a7a6cb0197c762f211fc952ab0fc1c793e)，保存成左列的文件名。 |

原包摘要固定在 `package.ps1` 中。校验不通过时请核对版本和来源，保留官方压缩包的原始内容。第三方软件与 Remote Talk 分开授权，使用和再分发前请参阅[组件与许可](COMPONENTS.md)。

## 从提交生成发行包

在干净的独立 Git 仓库中运行以下命令。测试需要 Windows 简体中文和英语的桌面识别与合成语音包。测试仅使用合成音频和临时密钥，不向在线服务发起请求。

```powershell
.\package.ps1 -RunTests
```

也可以用 `-Vendor` 指定本机存放上述三个文件的目录。如果从 GitHub 自动生成的源码 ZIP 编译，只有生成源码快照的完整打包流程需要先克隆含历史的 Git 仓库。

每次打包创建独立的 `build\package-*` 目录。脚本先用 Git 归档发布提交，然后在全新目录内编译主程序和诊断工具，核对原始组件摘要与驱动数字签名，生成文件清单。压缩完成后重新解压并逐文件检查。发布 ZIP 和外部 `SHA256SUMS.txt` 位于同一个输出目录中。

完整包的 `REVISION.txt` 保存源码提交号；`source` 提供 Remote Talk 和 10RemoteHub 的源码。随附的标准 VB-CABLE 为原厂二进制包，未包含该驱动的私有源代码。Microsoft 编译工具、Windows 系统组件、语音包和第三方编程应用需另行准备。
