<p align="center">
  <a href="https://github.com/Inginnng/EditHere/stargazers"><img src="https://img.shields.io/github/stars/Inginnng/EditHere?style=flat&amp;label=Stars&amp;labelColor=253553&amp;color=eca641&amp;logo=github&amp;logoColor=white" alt="GitHub Stars"></a>
  <a href="https://github.com/Inginnng/EditHere/releases"><img src="https://img.shields.io/github/downloads/Inginnng/EditHere/total?label=Downloads&amp;labelColor=253553&amp;color=3674ed" alt="Total downloads"></a>
  <a href="https://github.com/Inginnng/EditHere/releases/latest"><img src="https://img.shields.io/github/v/release/Inginnng/EditHere?label=Release&amp;labelColor=253553&amp;color=3674ed" alt="Latest release"></a>
  <a href="#download-and-install"><img src="https://img.shields.io/badge/Windows%20%C2%B7%20macOS%20%C2%B7%20Linux%20%C2%B7%20Web-253553" alt="Windows · macOS · Linux · Web"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/PolyForm%20Noncommercial%201.0.0-253553" alt="PolyForm Noncommercial 1.0.0"></a>
  <a href="https://hellogithub.com/repository/Inginnng/EditHere"><img src="https://abroad.hellogithub.com/v1/widgets/recommend.svg?rid=92e309a8378848d5823f34e72c86a498&amp;claim_uid=PpE4IYUeqyvVRBC" width="100" alt="Featured on HelloGitHub"></a>
</p>

<p align="center">
  <a href="#quick-start"><b>Start</b></a> ·
  <a href="#features">Demos</a> ·
  <a href="#download-and-install">Download</a> ·
  <a href="#set-up-with-ai">AI</a> ·
  <a href="#support-and-credits">Support</a> ·
  <a href="README.md">中文</a>
</p>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/readme/cover-en-dark.webp">
    <img src="assets/readme/cover-en-light.webp" width="1280" alt="EditHere — Show AI exactly what to change. Two boxes and a pin on a product page match three numbered notes in the sidebar.">
  </picture>
</p>

<p align="center">
  <b>EditHere pairs screenshots with your notes.</b><br>
  Circle a button, move a card or mark a video frame. Your AI sees exactly where and when to make the edit.
</p>

<p align="center">
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64-setup.exe"><b>Windows</b></a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-macos-universal.dmg">macOS</a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-linux-x86_64.AppImage">Linux</a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip">Offline web</a>
</p>

<p align="center"><sub>
  <a href="CHANGELOG.md">Changelog</a> &nbsp;·&nbsp;
  <a href="https://github.com/Inginnng/EditHere">GitHub</a> &nbsp;·&nbsp;
  <a href="https://gitee.com/InnGing/EditHere">Gitee</a> &nbsp;·&nbsp;
  <a href="https://atomgit.com/Inginnng/EditHere">AtomGit</a>
</sub></p>

## Quick start

### Make your first annotation in a browser

The offline editor has Chinese controls. The labels below match what you’ll see on screen.

1. **Open the app.** [Download the offline web app](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip), extract it and double-click `EditHere.html`. Click **打开示例画布** (Open sample canvas) to load a dashboard. No installation or API key required.
2. **Mark a button.** Press <kbd>R</kbd> or click **框** (Box). Draw a rectangle around **Export** at the top right of the dashboard. Type “Rename Export to Download report” and click **保存批注** (Save note). The sidebar should show one note.
3. **Export the result.** Click **导出反馈** (Export feedback). Leave **原图嵌入 JSON** (Embed image) unchecked and click **复制 JSON 与图片** (Copy JSON and image). The browser downloads `示例仪表盘-feedback.zip` with the original PNG and a JSON file containing the note and its coordinates.

Close the export dialog and click **打开** (Open) to reload the ZIP. If prompted to replace the canvas, confirm once the download is complete. To apply it to a project, give both files to an AI agent that can edit the source, or [start a review from your project](#try-it-in-your-project).

### Edit the headphone example

[**Download the product page with three notes**](https://github.com/Inginnng/EditHere/raw/refs/heads/codex/native/assets/readme/quickstart-en.zip). **Keep this ZIP intact.** In the web app, click **打开** (Open) and select `quickstart-en.zip`. Click the pencil next to note 2, change the request to “Make the button blue,” save and export again.

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/readme/result-en-dark.webp">
    <img src="assets/readme/result-en-light.webp" width="1280" alt="The revised example reads “Hear every detail.” The button is orange and the color picker is gone.">
  </picture>
  <br><sub>The example after the original three edits. EditHere records the requests. Your agent changes the code.</sub>
</p>

### Try it in your project

On Windows or macOS, open a project in Codex or Claude Code and paste this prompt. On Linux, see the [AppImage and CLI guide](docs/LINUX.en.md). The agent needs to be able to run the project locally, take screenshots and edit the source.

```text
Follow https://github.com/Inginnng/EditHere/blob/HEAD/docs/AI-SETUP.en.md
to set up EditHere and the edithere skill. Reuse any existing installation.
Verify the CLI and skill, run this project and take a screenshot of its home page.
Open the screenshot in EditHere and wait for me to submit my notes.
Apply the changes, test them and show me a fresh screenshot for review.
```

Mark what you want changed and click **Finish and return to AI**. To capture the screen yourself, press <kbd>Alt</kbd> + <kbd>Shift</kbd> + <kbd>2</kbd> in the desktop app. On macOS, use Option in place of Alt. [More setup options](#set-up-with-ai)

<details>
<summary><b>Watch a review from the first screenshot to the handoff</b></summary>

![An agent opens a screenshot, waits for notes and reads the submitted feedback.](assets/readme/hero-en.gif)

</details>

## Features

![A component moves 48 pixels left, an image set has numbered notes, and a video has a marker at 3.20 seconds.](assets/readme/features.svg)

| What to change | How to show it |
| --- | --- |
| A button label or color | **Click or draw a box**, then type the new wording or color. In Smart Select, scroll to cycle through overlapping targets. |
| A card’s position or size | Enable **Explode** and drag or resize the card. The agent gets the original and final coordinates even without a written note. |
| A product photo | **Drop in a replacement** and choose to embed it. Move, resize or rotate it. Each image gets its own number. |
| A shared detail on several screens | Add up to 64 pages to an [image set](docs/PROJECT-REVIEW.en.md). Leave notes on individual pages or the **whole set**, then review updated pages in place. |
| A subtitle covering a face | **Pause and box the subtitle.** Feedback includes the frame and its timestamp. Click the timeline marker to revisit it. |
| A request for a text-only AI | Turn notes and screenshots into an **editable checklist** with desktop [AI Analysis](docs/AI-INSTRUCTIONS.en.md). This option requires a model API key. |

### Watch the tools in action

<sub>Expand a demo to watch it here. Some recordings show earlier versions of the interface.</sub>

<details>
<summary><b>Annotate and move</b> · Select, drag and resize</summary>

![Smart Select, point notes, box notes and global feedback](assets/readme/annotate-en.gif)

![Explode lets you move a button and resize a card](assets/readme/explode-en.gif)

**Need a smaller region?** With Explode enabled, press `R` and draw a box, even inside an existing selection. Release to move or resize it. Press `Delete` to remove the selection and restore the original position while keeping your text. You are moving pixels in a screenshot. Your agent implements the layout in the project.

</details>

<details>
<summary><b>Image sets</b> · Review several pages together (Chinese UI)</summary>

![Review individual pages, add a group note and check updated screenshots](assets/readme/image-set-zh.gif)

The feedback lists every page and attaches images only for pages with notes or layout changes. A group note such as “Use the same orange for every purchase button” travels separately. Stable page IDs let the agent replace only the screenshots that changed, keeping the rest in order.

</details>

<details>
<summary><b>Video</b> · Pause, mark a frame and jump back</summary>

![Add time-stamped notes and use timeline markers to find them again](assets/readme/video-en.gif)

Only frames with notes or layout changes appear in the feedback. Video support depends on your system or browser codecs.

</details>

<details>
<summary><b>AI Analysis</b> · Turn visual notes into text (Chinese UI)</summary>

![Review, edit and copy a checklist in AI Analysis](assets/readme/ai-interpretation-zh.gif)

The recording replays a sample response locally. In the desktop app, configure a provider in **Settings → Labs**. Starting an analysis sends the current images and notes to that provider and uses your API credits.

</details>

<details>
<summary><b>Desktop tools</b> · Capture, pin, pick colors, scroll and recognize text</summary>

**Capture and pin.** Annotate a selection or pin it over another window for reference. Press `C` to pick a color.

![Select a region, style the screenshot and pin it](assets/readme/capture-en.gif)

**Scrolling capture.** Select a region, scroll to stitch it together, then crop or annotate the result.

![Preview the stitched screenshot as you scroll](assets/readme/scrolling-en.gif)

**Local OCR.** Select a line to highlight it on the image. Copy one line or the full text.

![Review recognized text and find the corresponding line in the original](assets/readme/ocr-en.gif)

</details>

## Download and install

<a id="desktop-and-web-editions"></a>

| Platform | Get the latest release |
| --- | --- |
| **Windows x64** | [Installer](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64-setup.exe) or [portable ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-win-x64.zip). Extract the ZIP in full before opening `EditHere.exe`. |
| **macOS 14+** | [Universal DMG](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-macos-universal.dmg) · Preview for Apple Silicon and Intel. |
| **Linux x86_64** | [AppImage](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-linux-x86_64.AppImage) · Preview. Make it executable and run it. |
| **Offline web** | [Web ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web.zip). Extract and open `EditHere.html`. No installation or server required. |

[All releases](https://github.com/Inginnng/EditHere/releases) · [SHA-256 checksums](https://github.com/Inginnng/EditHere/releases/latest/download/SHA256SUMS.txt) · [Web guide](web/README.en.md) · [Platforms and packages](docs/DISTRIBUTION.en.md)

<details>
<summary><b>Permissions, upgrades and system warnings</b></summary>

- **Windows** targets Windows 10 version 1809 or later. The installer runs per user. If you add EditHere to PATH, restart your terminal and AI tool. In-app updates verify a project signature and SHA-256. Windows may still show an unknown publisher warning. Versions 0.12.7 and earlier need [one manual upgrade](docs/SECURITY.md).
- **macOS** preview builds have not been notarized. Drag the app to Applications. Screen capture requires Screen Recording permission. Reading system control bounds requires Accessibility. You can import existing images without either permission.
- The **Linux** preview targets Ubuntu 24.04. Capture and automatic scrolling depend on X11 or Wayland. Local OCR uses Tesseract. See the [Linux guide](docs/LINUX.en.md).

</details>

## Set up with AI

After the [initial setup](#try-it-in-your-project), ask your agent for a review directly in the project chat.

> Open the home page and shopping bag in EditHere so I can review them together. Wait for me to submit, apply my notes to the code and show me fresh screenshots of the pages you changed.

The [desktop setup guide](docs/AI-SETUP.en.md) covers Windows and macOS. On Linux, see the [AppImage and CLI guide](docs/LINUX.en.md). In a regular chat, paste the annotated image yourself. **Annotating, exporting and sharing feedback with your agent require no model API key in EditHere.**

<details>
<summary><b>Portable setup, Web Agent, MCP and DeepSeek Harness</b></summary>

- **Portable Windows installation** — Add this to the [quick start prompt](#try-it-in-your-project). “Use the fully extracted ZIP and call `edithere-cli.exe` by its absolute path. Skip the installer and leave PATH and startup settings unchanged.”
- **Desktop MCP** — Connect an installed copy of EditHere using the [desktop connector](connector/README.md). For remote projects, see [VS Code Remote SSH](docs/AGENT-CLI.en.md#vs-code-remote-ssh-remote-projects-and-local-windows-annotation).
- **Web Agent** — [Download the ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web-agent.zip) and follow the [setup guide](web/AI-SETUP.en.md). MCP Apps can embed EditHere in compatible clients with Node.js 20+. Browser mode works with Node.js 18+ and usually needs you to return to the chat and say “Continue” after submitting.
- **DeepSeek Harness** — [Download the DSH package](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-dsh.zip) and follow the [DSH guide](dsh/README.md) for its local image-set service, CLI and skill.

</details>

<details>
<summary><b>How do I collect feedback from the command line?</b></summary>

With `edithere-cli` on PATH, use the headphone sample above. **For the CLI, extract the sample** and open a terminal in the folder containing `sono-en-feedback.png`.

**Windows · PowerShell**

```powershell
$inputImage = (Resolve-Path ./sono-en-feedback.png).Path
$outputFile = Join-Path $PWD ("review-" + [guid]::NewGuid() + ".json")
edithere-cli annotate $inputImage --output $outputFile
```

**macOS · Linux**

```sh
edithere-cli annotate "$PWD/sono-en-feedback.png" --output "$(mktemp -d)/review.json"
```

`annotate` waits for the user to submit. `open` only opens the input. Keep the companion image with the feedback JSON. Coordinates are in image pixels, so account for scaling when mapping them to the page.

[CLI guide](docs/AGENT-CLI.en.md) · [Agent skill](skills/edithere/SKILL.md) · [Feedback format](docs/FEEDBACK.md) · [Image](schema/feedback-minimal-v4.schema.json) / [image set](schema/image-set-feedback-v1.schema.json) / [video](schema/video-feedback-v1.schema.json) schemas

</details>

## FAQ

<details>
<summary><b>What leaves my device? When would I use AI Analysis?</b></summary>

Capture, region detection, OCR and annotation run locally. When you share feedback with an external AI tool, that tool handles the data. The desktop app checks for updates online. You can disable startup checks in settings.

For a text-only handoff, enable [AI Analysis](docs/AI-INSTRUCTIONS.en.md) in **Settings → Labs**. It is off by default. Starting an analysis sends the current images and notes to your chosen provider using your own API credits. You can edit, copy or save the resulting checklist.

</details>

<details>
<summary><b>Why is “Finish and return to AI” disabled?</b></summary>

The button is available while an agent is waiting for feedback. If you opened the image yourself or the session has ended, use the export menu to copy the annotated image or share the JSON with the original.

</details>

<details>
<summary><b>Can I come back to a project later?</b></summary>

Yes. Desktop projects use `.edithere` and web projects use `.edithere-web.json`. These are separate formats. Image sets keep all their pages. Video projects keep frames with notes or layout changes. Playback requires the source video, which you can relink if it moves.

</details>

## Community and contributions

[Report an issue](https://github.com/Inginnng/EditHere/issues) · [Build and development](docs/DEVELOPMENT.en.md) · [Contributing](CONTRIBUTING.md) · [Contributor agreement](CLA.md) · [Changelog in Chinese](CHANGELOG.md)

Please include your OS, EditHere version, steps to reproduce and an example you can share publicly. You can also join feedback group **1018416966** on QQ and mention GitHub.

## Support and credits

<a id="a-note-from-the-author"></a>

I'm Yinji, a student developer.

I started building EditHere because I could get a working interface from one sentence, then spend a whole paragraph trying to describe where a button should go. I wanted to point at the part I meant, show how big it should be and move it into place. That's how EditHere began.

If EditHere helps you, a star on [GitHub](https://github.com/Inginnng/EditHere) means a lot to me. You can also [share feedback](https://github.com/Inginnng/EditHere/issues) or [email me about sponsoring development](mailto:inginnng@163.com?subject=EditHere%20Sponsorship).

<p align="center">
  <a href="https://linux.do/"><img src="assets/readme/thanks/linux-do.png" width="72" alt="LINUX DO"></a>
  &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;
  <a href="https://hellogithub.com/repository/Inginnng/EditHere"><img src="assets/readme/thanks/hellogithub.png" width="72" alt="HelloGitHub"></a>
</p>

Thanks to [LINUX DO](https://linux.do/) for testing and feedback, to [HelloGitHub](https://hellogithub.com/repository/Inginnng/EditHere) for featuring EditHere in [issue 127](https://hellogithub.com/periodical/volume/127), and to everyone who has reported issues, contributed code or shared the project.

## License and commercial use

EditHere is source-available under [PolyForm Noncommercial 1.0.0](LICENSE). Follow the [license terms](LICENSING.md) and retain the required notices for noncommercial use, modification and distribution. **Commercial use requires separate written permission from the author.** See [commercial licensing](COMMERCIAL-LICENSE.md) or email <inginnng@163.com>.

[Trademark policy](TRADEMARK-POLICY.md) · [Third-party notices](packaging/THIRD-PARTY-NOTICES.md)

## Star History

<p align="center">
  <a href="https://star-history.com/#Inginnng/EditHere&amp;Date">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=Inginnng/EditHere&amp;type=Date&amp;theme=dark">
      <img src="https://api.star-history.com/svg?repos=Inginnng/EditHere&amp;type=Date" width="820" alt="EditHere · GitHub Star History">
    </picture>
  </a>
</p>
