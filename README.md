<p align="center">
  <img src="assets/icons/edithere-256.png" width="132" alt="EditHere 应用图标"><br>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/brand/edithere-wordmark-light.svg">
    <img src="assets/brand/edithere-wordmark.svg" width="268" alt="EditHere">
  </picture>
</p>

<p align="center">
  <b>把修改意见标在画面上，让 AI 照着改。</b><br>
  用 EditHere 在本机批注图片和视频，圈出按钮、拖动卡片，或标记某一帧。<br>
  Codex、Claude Code 等编程助手能对照批注修改代码，再把新截图交给你确认。
</p>

<p align="center">
  <a href="#项目荣誉"><img src="assets/readme/awards/honor-intel-zh.svg" width="244" alt="荣耀·英特尔 AI 智造创新赛 · 研发赛道第一名"></a>
  <a href="#项目荣誉"><img src="assets/readme/awards/openatom-zh.svg" width="244" alt="第四届开放原子大赛 · 创新软件奖"></a>
</p>

<p align="center">
  <a href="https://github.com/Inginnng/EditHere/stargazers"><img src="https://img.shields.io/github/stars/Inginnng/EditHere?style=flat&amp;label=Stars&amp;labelColor=253553&amp;color=eca641&amp;logo=github&amp;logoColor=white" alt="GitHub Stars"></a>
  <a href="https://github.com/Inginnng/EditHere/releases"><img src="https://img.shields.io/github/downloads/Inginnng/EditHere/total?label=Downloads&amp;labelColor=253553&amp;color=3674ed" alt="累计下载量"></a>
  <a href="https://github.com/Inginnng/EditHere/releases/latest"><img src="https://img.shields.io/github/v/release/Inginnng/EditHere?label=Release&amp;labelColor=253553&amp;color=3674ed" alt="最新版本"></a>
  <a href="#下载与安装"><img src="https://img.shields.io/badge/Windows%20%C2%B7%20macOS%20%C2%B7%20Linux%20%C2%B7%20Web-253553" alt="Windows · macOS · Linux · Web"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/PolyForm%20Noncommercial%201.0.0-253553" alt="PolyForm Noncommercial 1.0.0"></a>
  <a href="https://hellogithub.com/repository/Inginnng/EditHere"><img src="https://abroad.hellogithub.com/v1/widgets/recommend.svg?rid=92e309a8378848d5823f34e72c86a498&amp;claim_uid=PpE4IYUeqyvVRBC" width="100" alt="HelloGitHub 推荐"></a>
</p>

<p align="center">
  <a href="https://inginnng.github.io/EditHere/zh/"><b>在线试用</b></a> ·
  <a href="#核心功能">演示</a> ·
  <a href="#快速上手">怎么用</a> ·
  <a href="#下载与安装">下载</a> ·
  <a href="#接入-ai">接入 AI</a> ·
  <a href="#支持与致谢">支持</a> ·
  <a href="README.en.md">English</a>
</p>

<details id="平台提示">
  <summary align="center"><sub>
    <b>平台提示</b> &nbsp;·&nbsp;
    <a href="CHANGELOG.md">更新日志</a> &nbsp;·&nbsp;
    <a href="https://github.com/Inginnng/EditHere">GitHub</a> &nbsp;·&nbsp;
    <a href="https://gitee.com/InnGing/EditHere">Gitee</a> &nbsp;·&nbsp;
    <a href="https://atomgit.com/Inginnng/EditHere">AtomGit</a>
  </sub></summary>

**平台权限、升级和系统提示**

- **Windows** 最低构建目标为 Windows 10 1809。安装器默认安装到当前用户目录，可选择加入 PATH，修改后需重开终端和 AI 工具。应用内更新会验证项目签名和 SHA-256，首次运行仍可能出现系统提示。0.12.7 及更早版本需[手动升级一次](docs/SECURITY.md)。
- **macOS** 预览版尚未公证。将应用拖入「应用程序」文件夹。首次截图需要屏幕录制权限，读取系统控件边界需要辅助功能权限。导入已有图片无需这两项权限。
- **Linux** 预览版面向 Ubuntu 24.04。截图和自动滚动能力因 X11 与 Wayland 而异。本地 OCR 需安装 Tesseract，详见 [Linux 说明](docs/LINUX.md)。

</details>

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/walkthrough-zh-still.webp">
    <img src="assets/readme/walkthrough-zh.webp" width="1200" alt="在耳机商品页框住购买按钮，写下「按钮改成耳机同款橙色」，提交后查看按钮已变橙的新截图。">
  </picture>
  <br><sub>Web Agent 实录　·　框选按钮 → 写下意见 → 提交 → 复审</sub>
</p>

## <img src="assets/readme/marks/features.svg" width="37" align="absmiddle" alt="">核心功能

### <img src="assets/readme/marks/01.svg" width="43" align="absmiddle" alt="">图片批注 · 一张图标出多处修改

标题换成「听见每个细节」，购买按钮改成耳机同款橙色，再去掉右下角的颜色选项。画面上的编号和右侧的意见一一对应。

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce) and (prefers-color-scheme: dark)" srcset="assets/readme/cover-zh-dark.webp">
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/cover-zh-light.webp">
    <img src="assets/readme/annotate-zh.webp" width="1200" alt="框住商品页的标题和购买按钮，再用点批注标记颜色选项。右侧依次列出三条意见。">
  </picture>
</p>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/readme/result-zh-dark.webp">
    <img src="assets/readme/result-zh-light.webp" width="1200" alt="左图标出三处修改，右图展示修改结果。标题已替换，按钮变橙，颜色选项已移除。">
  </picture>
</p>

用 **点批注** 指向图标或文字，用 **框批注** 圈出整块区域。开启 **智能选块** 后，悬停就能预览范围，滚动滚轮可从按钮切换到外层卡片。

「整页留白再多一点」可以写成**全局意见**。要换配图，也可以直接拖入新图，摆好位置、大小和角度。

### <img src="assets/readme/marks/02.svg" width="43" align="absmiddle" alt="">大爆炸 · 拖动组件调整布局

想把右上角的 **Export** 按钮挪到 **Overview** 旁边？开启「大爆炸」，框住按钮，拖到标题右侧。

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/layout-zh-still.webp">
    <img src="assets/readme/layout-zh.webp" width="1200" alt="开启大爆炸，框住 Export 按钮并移到 Overview 旁。箭头连接按钮的原位置和新位置。">
  </picture>
</p>

这次没有输入文字。EditHere 记录了按钮的原始范围和**向左移动 513 像素**的结果，AI 可以据此修改代码。原位置的空白只出现在截图预览中。

<details>
<summary><b>移动、缩放与精确选框</b></summary>

拖动边缘可以缩放。按住 <kbd>Ctrl</kbd> / <kbd>⌘</kbd> 可以多选并一起移动。按 <kbd>R</kbd> 可在原选区内重新画框，按 <kbd>Delete</kbd> 取消选框并复位，保留已有的文字批注。

<img src="assets/readme/explode-zh.webp" width="1200" alt="框住 Export 按钮，移到标题旁，拖动手柄放大，再打开组件布局核对位置和尺寸。">

</details>

<a id="组图演示"></a>

### <img src="assets/readme/marks/03.svg" width="43" align="absmiddle" alt="">项目组图 · 一次评审多个页面

把首页、商品详情和购物袋放进同一组图。在详情页开启「大爆炸」，用「框组件」选中商品图，按住 <kbd>Shift</kbd> 向外拖动角点，等比放大到原来的 **1.33 倍**。

这次缩放只记录在详情页。要把三页的购买按钮都改成橙色，写一条**整组意见**就够了。

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/image-set-zh-still.webp">
    <img src="assets/readme/image-set-zh.webp" width="1200" alt="在商品详情页开启大爆炸，框住耳机图片，按住 Shift 向外拖动两个对角将图片放大。在购物袋页添加整组意见，提交后复审放大的商品图和橙色按钮。">
  </picture>
</p>

一组最多容纳 **64 页**。提交时保留完整页面索引，只附上有批注或布局变化的截图。AI 改完后可以只替换有变化的页面，你仍能按原顺序复审。[了解项目组图](docs/PROJECT-REVIEW.md)

### <img src="assets/readme/marks/04.svg" width="43" align="absmiddle" alt="">视频批注 · 精确到帧

在 **1.6 秒** 暂停，框住标题，写下「标题晚半秒出现」。拖到 **4.4 秒**，开启「大爆炸」，用「框组件」选中底部字幕，直接向上拖动 **90 像素**。

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/video-zh-still.webp">
    <img src="assets/readme/video-zh.webp" width="1200" alt="在 1.6 秒处批注标题的出现时间，在 4.4 秒处用大爆炸把字幕向上拖动 90 像素，再点击第一个时间标记回到标题画面。">
  </picture>
</p>

点击时间轴下的标记，就能跳回对应画面。EditHere 只提交有批注或布局调整的帧，附上**时间戳、帧截图和位置数据**。拖动字幕不会改写原视频，实际剪辑由收到反馈的人或 AI 完成。

### <img src="assets/readme/marks/05.svg" width="43" align="absmiddle" alt="">桌面截图 · 批注与贴图

按 <kbd>Alt</kbd> + <kbd>Shift</kbd> + <kbd>2</kbd> 截图，macOS 用 <kbd>Option</kbd> + <kbd>Shift</kbd> + <kbd>2</kbd>。选中区域后可以直接批注，也可以把参考图置顶，放在正在修改的页面旁边对照。

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/capture-zh-still.webp">
    <img src="assets/readme/capture-zh.webp" width="1200" alt="框住商品图，调整圆角和阴影，再把截图贴在桌面上拖动对照。">
  </picture>
</p>

| 工具 | 用法 |
| --- | --- |
| 滚动长截图 | 框住滚动区域，边滚动边拼接，给整张长页面提意见。 |
| 本地文字识别（OCR） | 从截图里提取文字，点选识别结果定位原文，复制单行或整段。 |
| 取色 | 截图时按 <kbd>C</kbd>，复制鼠标指向位置的颜色值。 |
| 置顶贴图 | 缩放、旋转参考图，或调低透明度来比对细节。 |

<details>
<summary><b>观看滚动长截图</b></summary>

<img src="assets/readme/scrolling-zh.webp" width="1200" alt="框住规格页，向下滚动查看拼接预览，完成后打开整张长图。">

</details>

<details>
<summary><b>观看本地文字识别</b></summary>

<img src="assets/readme/ocr-zh.webp" width="1200" alt="选中商品规格表，运行本地 OCR，点击识别结果核对原文。">

</details>

<a id="ai-解析演示"></a>

### <img src="assets/readme/marks/06.svg" width="43" align="absmiddle" alt="">AI 解析 · 实验室功能

**仅桌面版提供，默认关闭。** 如果对方只能接收文字，可以把截图、批注和布局变化整理成一份可编辑的修改清单。普通批注、导出和「完成并返回 AI」都不需要开启它。

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/readme/ai-interpretation-zh-still.webp">
    <img src="assets/readme/ai-interpretation-zh.webp" width="1200" alt="在设置的实验室里开启 AI 解析，查看模型服务，回到工作台运行解析，核对、编辑并复制修改清单。模型回复为本地回放。">
  </picture>
</p>

在 **设置 → 实验室** 开启「AI 解析」，配置模型服务和自己的 API Key。回到工作台，打开「AI 解析」，核对内容后再运行解析。生成的清单可以编辑、复制或保存为文本文件。

<sub>演示中的模型回复为本地回放。只有主动运行解析，EditHere 才会把本次图文发给你配置的模型服务，并消耗你的 API 额度。[查看配置与数据说明](docs/AI-INSTRUCTIONS.md)</sub>

## <img src="assets/readme/marks/start.svg" width="37" align="absmiddle" alt="">快速上手

<a id="让-ai-发起一轮修改"></a>

<a id="在自己的项目里试用"></a>

### 让 AI 打开你的项目

在 Windows 或 macOS 上，用 Codex 或 Claude Code 打开你的项目，把下面这段发给它。它需要有运行项目、截图和修改源码的权限。Linux 用户可参考 [AppImage 与 CLI 用法](docs/LINUX.md)。

```text
按 https://github.com/Inginnng/EditHere/blob/HEAD/docs/AI-SETUP.md
配置 EditHere 和当前工具的 edithere skill。优先复用已有程序，验证 CLI 和技能。
运行当前项目，把首页截图交给 EditHere，让我标注。
等我提交后，按批注修改代码并验证，再把更新后的截图交给我复审。
```

画面打开后，圈出想改的地方，写下意见，点 **「完成并返回 AI」**。如果使用开头演示的 Web Agent 浏览器模式，点 **「反馈」**，再回到原对话说「继续」。

<details>
<summary><b>观看桌面版提交与复审</b></summary>

<sub>演示使用桌面版工作台和本地模拟的 Agent 会话，复审画面为预先准备的示例。</sub>

<img src="assets/readme/hero-zh.webp" width="1200" alt="在桌面工作台框住购买按钮，填写改色意见，点击完成并返回 AI，再检查新截图中的橙色按钮。">

</details>

<a id="自己打开画面批注"></a>

### 自己截图或导入素材

1. 打开[网页版](https://inginnng.github.io/EditHere/editor/)，拖入图片或视频，素材在本机处理。也可以用[桌面版](https://github.com/Inginnng/EditHere/releases/latest)截图，或解压[离线 Web 版](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip)，双击 `EditHere.html` 后拖入素材。
2. 按 <kbd>R</kbd> 框出要改的地方，写下意见并保存。想调整位置就开启「大爆炸」直接拖动。
3. 桌面版可以复制带批注的图片发给同事或 AI。在离线 Web 版点「导出反馈」，保持「原图嵌入 JSON」未勾选，再点「复制 JSON 与图片」，浏览器会下载反馈包。解压后把原图和 JSON 一起交给 AI。

**截图、批注和导出都在本机完成，不需要模型密钥。** 手动导出后，由你决定将反馈交给谁。

## <img src="assets/readme/marks/download.svg" width="37" align="absmiddle" alt="">下载与安装

<a id="选择使用方式"></a>

| 平台 | 下载最新正式版 |
| --- | --- |
| **Windows x64** | [安装器](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64-setup.exe) · [免安装 ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64.zip) 需完整解压后运行 `EditHere.exe` |
| **macOS 14+** | [通用 DMG](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-macos-universal.dmg) · 预览版，支持 Apple Silicon 和 Intel |
| **Linux x86_64** | [AppImage](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-linux-x86_64.AppImage) · 预览版，赋予执行权限后运行 |
| **离线 Web** | [网页 ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip)，解压后双击 `EditHere.html`，无需安装 |

[全部发行版](https://github.com/Inginnng/EditHere/releases) · [SHA-256 校验和](https://github.com/Inginnng/EditHere/releases/latest/download/SHA256SUMS.txt) · [网页版说明](web/README.md) · [平台与分发目录](docs/DISTRIBUTION.md)

<p align="center"><sub>
  <a href="#平台提示">平台提示</a> &nbsp;·&nbsp;
  <a href="CHANGELOG.md">更新日志</a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere">GitHub</a> &nbsp;·&nbsp;
  <a href="https://gitee.com/InnGing/EditHere">Gitee</a> &nbsp;·&nbsp;
  <a href="https://atomgit.com/Inginnng/EditHere">AtomGit</a>
</sub></p>

## <img src="assets/readme/marks/connect.svg" width="37" align="absmiddle" alt="">接入 AI

[桌面配置指南](docs/AI-SETUP.md)介绍了如何让 AI 找到 EditHere 和配套技能。配置好后，用一句话就能发起多页评审。

> 用 EditHere 把首页、详情页和购物袋一起打开。等我提交后按意见修改，只更新改过的截图，让我在原组图里复审。

<details>
<summary><b>免安装版、Web Agent、MCP 和 DeepSeek Harness</b></summary>

- **Windows 免安装版**可以沿用[快速上手中的提示词](#让-ai-打开你的项目)，补充「使用完整解压的 ZIP，通过绝对路径调用 `edithere-cli.exe`，不运行安装器，不改 PATH 或开机启动」。
- **桌面 MCP** 可通过[桌面连接器](connector/README.md)调用已安装的 EditHere。远程项目可参考 [VS Code Remote SSH](docs/AGENT-CLI.md#vs-code-remote-ssh远程项目与本地-windows-标注)。
- **Web Agent** [下载 ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web-agent.zip)，按 [Web 安装指南](web/AI-SETUP.md)配置。MCP Apps 可在支持的客户端中内嵌工作台，需要 Node.js 20+。浏览器兼容模式支持 Node.js 18+，提交后通常需回到原对话说「继续」。
- **DeepSeek Harness** [下载 DSH 包](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-dsh.zip)，按 [DSH 说明](dsh/README.md)配置本机组图服务、CLI 和技能。

</details>

<details>
<summary><b>开发者如何通过命令行取得反馈？</b></summary>

把要批注的截图命名为 `home.png`，在图片所在目录里打开终端。以下命令假定 `edithere-cli` 已加入 PATH。

**Windows · PowerShell**

```powershell
$inputImage = (Resolve-Path ./home.png).Path
$outputFile = Join-Path $PWD ("review-" + [guid]::NewGuid() + ".json")
edithere-cli annotate $inputImage --output $outputFile
```

**macOS · Linux**

```sh
edithere-cli annotate "$PWD/home.png" --output "$PWD/review-$(date +%s).json"
```

`annotate` 会等待用户提交，`open` 仅打开素材。读取反馈时请保留配套原图。位置和尺寸以图像像素为单位，映射到页面时要考虑缩放比例。

[AI 与命令行](docs/AGENT-CLI.md) · [配套技能](skills/edithere/SKILL.md) · [反馈字段](docs/FEEDBACK.md) · [图片](schema/feedback-minimal-v4.schema.json) / [组图](schema/image-set-feedback-v1.schema.json) / [视频](schema/video-feedback-v1.schema.json) Schema

</details>

## <img src="assets/readme/marks/faq.svg" width="37" align="absmiddle" alt="">常见问题

<details>
<summary><b>图片会上传吗？需要开启实验室的 AI 解析吗？</b></summary>

截图、选块、OCR 和批注都在本机完成。把反馈交给外部 AI 后，数据由该工具处理。桌面版会联网检查更新，可在设置中关闭启动检查。

如果对方只接收文字，可在桌面版「设置 → 实验室」开启 [AI 解析](docs/AI-INSTRUCTIONS.md)。它默认关闭，主动运行解析时才会把本次待解析的图文发给你配置的模型服务，使用你的 API 额度。生成的修改清单可以编辑、复制或保存。

</details>

<details>
<summary><b>为什么「完成并返回 AI」是灰色的？</b></summary>

只有正在等待你提交的 AI 会话才会启用它。自行打开图片，或原会话已结束时，可以在导出菜单选择「复制带批注图片」或「复制 JSON 与原图」。离线 Web 版对应的选项叫「复制 JSON 与图片」。

</details>

<details>
<summary><b>可以保存项目，下次接着改吗？</b></summary>

可以。桌面版保存为 `.edithere`，Web 版保存为 `.edithere-web.json`，两种项目格式独立。组图会保留所有页面。视频项目只保存有批注或布局调整的帧，继续播放需要源视频，文件移走后可以重新关联。

</details>

## <img src="assets/readme/marks/awards.svg" width="37" align="absmiddle" alt="">项目荣誉

**2026 荣耀·英特尔 AI 智造创新赛**\
[**研发赛道第一名**](https://finance.sina.com.cn/roll/2026-12-18/doc-inkephrn3139134.shtml)

**第四届开放原子大赛 · 2026 开源行业解决方案创新赛**\
[**创新软件奖**](https://www.oschina.net/oa2026/winners#special-software) · 《面向AIGC 创作的可视化反馈与迭代工具》

## <img src="assets/readme/marks/community.svg" width="37" align="absmiddle" alt="">交流与贡献

[反馈问题或建议](https://github.com/Inginnng/EditHere/issues) · [构建与开发](docs/DEVELOPMENT.md) · [贡献指南](CONTRIBUTING.md) · [贡献者许可协议](CLA.md) · [更新日志](CHANGELOG.md)

反馈 QQ 群 **1018416966**，加群请注明来自 GitHub。提交问题时请附系统版本、EditHere 版本、复现步骤和可以公开的示例。

## <img src="assets/readme/marks/thanks.svg" width="37" align="absmiddle" alt="">支持与致谢

<a id="作者的话"></a>

我是印迹，学生个人开发者。

Vibe Coding 时 AI 像一台许愿机，一句话就能变出能跑的界面。可一旦要改细节，想法很清楚，表达起来却很困难。于是我想，能不能把需求直接标在图上——哪一块、多大、往哪挪，让想法先被看见，再被实现。EditHere 就是这个想法的产物。

如果 EditHere 帮到了你，欢迎在 [GitHub](https://github.com/Inginnng/EditHere) 点一颗 Star，或[告诉我哪里还不好用](https://github.com/Inginnng/EditHere/issues)。想赞助项目开发，可以[邮件联系我](mailto:inginnng@163.com?subject=EditHere%20Sponsorship)。

<p align="center">
  <a href="https://linux.do/"><img src="assets/readme/thanks/linux-do.png" width="72" alt="LINUX DO"></a>
  &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;
  <a href="https://hellogithub.com/repository/Inginnng/EditHere"><img src="assets/readme/thanks/hellogithub.png" width="72" alt="HelloGitHub"></a>
</p>

感谢 [LINUX DO](https://linux.do/) 社区的试用与建议，感谢 [HelloGitHub](https://hellogithub.com/repository/Inginnng/EditHere) 将 EditHere 收录进[第 127 期月刊](https://hellogithub.com/periodical/volume/127)。也谢谢每一位提交反馈、贡献代码和分享项目的朋友。

## <img src="assets/readme/marks/license.svg" width="37" align="absmiddle" alt="">许可与商业合作

EditHere 采用 [PolyForm Noncommercial 1.0.0](LICENSE) 源码可用许可。非商业使用、修改和分发须遵守[许可条款](LICENSING.md)并保留相应声明。**商业用途需另行取得作者书面授权**，详见[商业授权与合作](COMMERCIAL-LICENSE.md)，联系 <inginnng@163.com>。

[商标与品牌政策](TRADEMARK-POLICY.md) · [第三方声明](packaging/THIRD-PARTY-NOTICES.md)

## <img src="assets/readme/marks/history.svg" width="37" align="absmiddle" alt="">Star History

<p align="center">
  <a href="https://star-history.com/#Inginnng/EditHere&amp;Date">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=Inginnng/EditHere&amp;type=Date&amp;theme=dark">
      <img src="https://api.star-history.com/svg?repos=Inginnng/EditHere&amp;type=Date" width="820" alt="EditHere · GitHub Star History">
    </picture>
  </a>
</p>
