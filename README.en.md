<p align="center">
  <a href="#download-and-install"><b>Download</b></a> ·
  <a href="#features">Features</a> ·
  <a href="#set-up-with-ai">AI setup</a> ·
  <a href="README.md">简体中文</a>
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

## Quick start

1. **Open an image.** Drop one in or take a desktop screenshot with `Alt+Shift+2` (`Option+Shift+2` on macOS).
2. **Point to the change.** Box “Shop now” and write “Match the button to the orange headphones.” The numbers on the image match the notes in the sidebar.
3. **Send the feedback.** Copy the annotated image or share the JSON with the original. If [your AI started the session](#set-up-with-ai), click **Finish and return to AI**.

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/readme/result-en-dark.webp">
    <img src="assets/readme/result-en-light.webp" width="1280" alt="The revised example reads “Hear every detail.” The button is orange and the color picker is gone.">
  </picture>
  <br><sub>The same demo page after all three edits. EditHere records the requests. Your AI agent makes the code changes.</sub>
</p>

## Features

![A component moves 48 pixels left, an image set has numbered notes, and a video has a marker at 3.20 seconds.](assets/readme/features.svg)

**Annotate a detail.** [Click or draw a box](assets/readme/annotate-en.gif) and type the new copy or color. With Smart Select, scroll to cycle through overlapping targets.

**Move a component.** Turn on [Explode](assets/readme/explode-en.gif), then drag or resize a region. Your AI gets the original and final coordinates even if you leave the note blank.

**Swap an image.** Drop a replacement onto the canvas and choose to embed it. Move, resize or rotate it. Each image gets a numbered note.

**Review several screens.** Put up to 64 pages in an [image set](docs/PROJECT-REVIEW.en.md). Leave notes on individual pages or the whole set, then review updated pages in place.

**Mark a video frame.** [Pause and annotate](assets/readme/video-en.gif) when a subtitle obscures a face. The feedback includes the frame and its timestamp. Click the timeline marker to revisit it.

**Desktop tools** &nbsp; [Capture and pin](assets/readme/capture-en.gif) · [Scrolling capture](assets/readme/scrolling-en.gif) · [Local OCR](assets/readme/ocr-en.gif) · Color picker

<sub>Some linked demos show earlier versions of the interface.</sub>

<details>
<summary><b>Does the agent receive every screenshot in a set?</b></summary>

The feedback lists every page, but attaches images only for pages with notes or layout changes. A group note such as “Use the same orange for every purchase button” travels separately. The agent can use stable page IDs to replace just the screenshots that changed, keeping the rest in order.

</details>

<details>
<summary><b>What if Smart Select picks too much?</b></summary>

With Explode enabled, press `R` and draw a smaller box, even inside an existing selection. Release to move or resize that region. Press `Delete` to remove the selection and restore the original position while keeping your text. You are moving pixels in a screenshot. Your agent implements the layout in the project.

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

Paste this into an AI tool with access to your local terminal and files, such as Codex or Claude Code. You only need to [set it up once](docs/AI-SETUP.en.md).

```text
Follow https://github.com/Inginnng/EditHere/blob/HEAD/docs/AI-SETUP.en.md
to configure EditHere and the edithere skill for this tool. Reuse an existing
installation if possible. Otherwise, get the official release for my system.
Verify that the CLI runs and this tool can find the skill.
```

Then try this in your project chat.

> Open the home page and shopping bag in EditHere so I can review them together. Wait for me to submit, apply my notes to the code and show me fresh screenshots of the pages you changed.

Your agent needs to be able to run the project, take screenshots and edit source files. For a regular chat, you can paste the annotated image yourself. **Neither workflow requires a model API key in EditHere.**

<details>
<summary><b>Portable setup, Web Agent, MCP and DeepSeek Harness</b></summary>

- **Portable Windows installation** — Add “Use the fully extracted ZIP and call `edithere-cli.exe` by its absolute path. Skip the installer and leave PATH and startup settings unchanged.”
- **Desktop MCP** — Connect an installed copy of EditHere using the [desktop connector](connector/README.md). For remote projects, see [VS Code Remote SSH](docs/AGENT-CLI.en.md#vs-code-remote-ssh-remote-projects-and-local-windows-annotation).
- **Web Agent** — [Download the ZIP](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-web-agent.zip) and follow the [setup guide](web/AI-SETUP.en.md). MCP Apps can embed EditHere in compatible clients with Node.js 20+. Browser mode works with Node.js 18+ and usually needs you to return to the chat and say “Continue” after submitting.
- **DeepSeek Harness** — [Download the DSH package](https://github.com/Inginnng/EditHere/releases/latest/download/EditHere-dsh.zip) and follow the [DSH guide](dsh/README.md) for its local image-set service, CLI and skill.

</details>

<details>
<summary><b>How do I collect feedback from the command line?</b></summary>

```sh
edithere-cli annotate "/path/to/home.png" --output "/path/to/review-01.json"
```

Replace the paths with absolute paths and choose a new output file for each round. `annotate` waits for the user to submit. `open` only opens the input. Keep the companion image with the feedback JSON. Coordinates are in image pixels, so account for scaling when mapping them to the page.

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

<details>
<summary><b>A note from the author</b></summary>

I'm Yinji, a student developer.

I started building EditHere because I could get a working interface from one sentence, then spend a whole paragraph trying to describe where a button should go. I wanted to point at the part I meant, show how big it should be and move it into place. That's how EditHere began.

If EditHere helps you, a star on GitHub means a lot to me. I'd also love to hear about any problems you run into. Thanks for using it.

</details>

Thanks to [LINUX DO](https://linux.do/), [HelloGitHub](https://hellogithub.com/repository/Inginnng/EditHere) and everyone who has contributed ideas and feedback.

<p align="center">
  <a href="https://hellogithub.com/repository/Inginnng/EditHere"><img src="https://abroad.hellogithub.com/v1/widgets/recommend.svg?rid=92e309a8378848d5823f34e72c86a498&amp;claim_uid=PpE4IYUeqyvVRBC" width="200" alt="Featured on HelloGitHub"></a>
</p>

## License and commercial use

EditHere is source-available under [PolyForm Noncommercial 1.0.0](LICENSE). Follow the [license terms](LICENSING.md) and retain the required notices for noncommercial use, modification and distribution. **Commercial use requires separate written permission from the author.** See [commercial licensing](COMMERCIAL-LICENSE.md) or email <inginnng@163.com>.

[Trademark policy](TRADEMARK-POLICY.md) · [Third-party notices](packaging/THIRD-PARTY-NOTICES.md)

---

<p align="center">
  <a href="https://github.com/Inginnng/EditHere/releases/latest"><img src="https://img.shields.io/github/v/release/Inginnng/EditHere?label=Release&amp;labelColor=303b54&amp;color=3674ed" alt="Latest release"></a>
  <a href="https://github.com/Inginnng/EditHere/releases"><img src="https://img.shields.io/github/downloads/Inginnng/EditHere/total?label=Downloads&amp;labelColor=303b54&amp;color=3674ed" alt="Downloads"></a>
  <a href="https://star-history.com/#Inginnng/EditHere&amp;Date"><img src="https://img.shields.io/github/stars/Inginnng/EditHere?label=Stars&amp;labelColor=303b54&amp;color=3674ed" alt="Star history"></a>
</p>
<p align="center">
  <a href="https://github.com/Inginnng/EditHere">GitHub</a> &nbsp;·&nbsp;
  <a href="https://gitee.com/InnGing/EditHere">Gitee</a> &nbsp;·&nbsp;
  <a href="https://atomgit.com/Inginnng/EditHere">AtomGit</a>
</p>
