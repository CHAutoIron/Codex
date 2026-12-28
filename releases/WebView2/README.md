# AIOA 评审网页组件

AIOA V1.0.1.0 使用 Microsoft Edge WebView2 Runtime 打开 OA 评审网页。如果内置网页已经能打开，无需重复安装。请先关闭 AIOA，按系统选择一项，安装完成后重新打开 AIOA。

| 使用环境 | 安装包 | 操作 |
| --- | --- | --- |
| Windows 10 / 11 64 位，离线 | [Evergreen 独立安装程序](https://media.githubusercontent.com/media/CHAutoIron/Codex/main/releases/WebView2/MicrosoftEdgeWebView2RuntimeInstallerX64.exe) | 双击 EXE。此包内含 159.0.4402.78 版，联网后按公司策略更新。 |
| Windows 10 / 11，可联网 | [Evergreen 在线安装程序](https://raw.githubusercontent.com/CHAutoIron/Codex/main/releases/WebView2/MicrosoftEdgeWebview2Setup.exe) | 双击 EXE，由微软按系统架构下载并安装。 |
| Windows 7 SP1 64 位，离线 | [WebView2 109.0.1518.140 安装包](https://media.githubusercontent.com/media/CHAutoIron/Codex/main/releases/WebView2/AIOA-WebView2-Win7-SP1-x64-109.0.1518.140.zip) | 完整解压至本机，双击 `Install-WebView2.cmd`。请勿直接运行其中的通用安装 EXE。 |

Windows 7 及 WebView2 109 已停止安全更新。仅在 IT 批准的旧系统上使用。若终端策略限制脚本，请将安装包交给 IT 部署。Win7 压缩包内的命令文件由 AIOA 项目提供，用来比对 SHA-256 并按 WebView2 模式为当前用户安装。内部 EXE 保留微软原始签名。各包均未经原生 Windows 实机安装验证。

## 来源和核验

- Windows 10 / 11 的两个文件分别来自微软的 [x64 离线安装包](https://go.microsoft.com/fwlink/p/?LinkId=2124701) 和 [在线引导程序](https://go.microsoft.com/fwlink/p/?LinkId=2124703)。官方链接会随版本更新。
- Win7 版本来自 [Microsoft Update Catalog](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=322eb0af-cdbc-4a17-a8ca-f0ace4d4adc8) 的 x64 更新。外层文件 SHA-256 与微软目录一致，包内 EXE 的 SHA-256 与微软 OfflineManifest.gup 中 WebView2 项一致，为 `70d496873a0a1ca14ae0a038d25856b2121b1b4b7bad9801ce639b144bac41f8`。参阅 [微软对 Win7 支持范围的说明](https://blogs.windows.com/msedgedev/2022/12/09/microsoft-edge-and-webview2-ending-support-for-windows-7-and-windows-8-8-1/)。
- 下载后可在文件属性的「数字签名」中检查 Microsoft Corporation 主签名。通过 `certutil -hashfile 文件名 SHA256` 比对 [SHA256SUMS.txt](SHA256SUMS.txt)。两个离线包使用 Git LFS 存储，直接点表格中的下载链接即可。若使用 Git 克隆，请安装 Git LFS 并执行 `git lfs pull`。
- 此处仅提供 AIOA 的配套运行时。微软软件适用其随附许可条款。详见 [微软 WebView2 分发说明](https://learn.microsoft.com/microsoft-edge/webview2/concepts/distribution)。
