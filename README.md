# Vein

**One shortcut. A few letters. Return. Done.**

![Vein's home screen](assets/home.png)

Vein is a fast, private launcher for Mac, Windows and Linux. Open apps, find files, reuse what you copied, arrange windows, ask AI, and build your own commands, all without touching the mouse.

It is free, open source, and written in [Blood](https://blood-lang.org). No account, no subscription, no tracking.

## Why Vein

- **Fast.** A key press gives results in well under a millisecond, and a hidden Vein uses no processor time
- **Private.** Your data stays on your computer. Clipboard history, file search and AI are off until you switch them on
- **Yours.** Change the look, the shortcuts and the home screen, or add commands in any language
- **Everywhere.** The same Vein on Mac, Windows and Linux

## What it does

| | |
|---|---|
| **Find** | Apps, files, settings, open windows, emoji. Even words inside documents and pictures |
| **Calculate** | `15% of 80`, `3 km to miles`, `100 usd to eur`, `time in tokyo` |
| **Remember** | Clipboard history, snippets, quicklinks, notes. Passwords are left out |
| **Arrange** | Windows into halves, thirds and layouts, and whole workspaces with one key |
| **Plan** | Tasks, reminders, timers, habits. "tea in 20 minutes" is all you type |
| **Handle files** | Resize pictures, merge PDFs, convert video, rename a hundred files at once |
| **Ask AI** | OpenAI, Anthropic, Gemini, or a model on your own computer |
| **Extend** | Scripts, extensions and skins |

Everything is in **[Features](FEATURES.md)**, and what comes next is in the **[Roadmap](ROADMAP.md)**.

| | |
|---|---|
| ![System monitor](assets/monitor.png) | ![The Terminal skin](assets/terminal.png) |
| System monitor | The same Vein in its Terminal skin |

## Get it running

There are two ways: **[download it](#download-it)**, or **[build it yourself](#build-it-yourself)**.

## Download it

Take the file for your computer from the **[newest release](https://github.com/mohammedshuaau/vein/releases/latest)**, unpack it, and open *Read me first*.

| Your computer | File ends in |
|---|---|
| Mac with an Apple chip, macOS 15 or newer | `mac.zip` |
| Windows 11, Intel or AMD | `windows.zip` |
| Linux, Intel or AMD | `linux-x86_64.tar.gz` |

**The downloads are not signed**, so your computer warns you the first time:

- **Mac:** open Vein once, then choose **Open Anyway** in **System Settings › Privacy & Security**
- **Windows:** choose **More info**, then **Run anyway**. Smart App Control, where it is on, does not let Vein run at all

GitHub builds every release from the source you see here. To check a file: `gh attestation verify FILE --repo mohammedshuaau/vein`

## Build it yourself

That takes about ten minutes, most of them downloads. Pick your system:
**[Mac](#mac)** · **[Windows](#windows)** · **[Ubuntu and Debian](#ubuntu-and-debian)** · **[Other Linux](#other-linux)**

### Mac
You need macOS 15 or newer and a Mac with an Apple chip (M1 or later).

1. Install Apple's command line tools. A window asks you to confirm
   ```sh
   xcode-select --install
   ```
2. Install [Blood](https://blood-lang.org), the language that Vein is written in. Vein uses version 0.0.29 and fetches it by itself if yours is another one
   ```sh
   curl -fsSL https://blood-lang.org/install.sh | sh
   export PATH="$HOME/.blood/bin:$PATH"
   ```
3. Get Vein and build it
   ```sh
   git clone https://github.com/mohammedshuaau/vein.git
   cd vein
   scripts/build-mac.sh
   ```
4. Move `Vein.app` to your Applications folder if you like, and open it
   ```sh
   open Vein.app
   ```

### Windows
You need Windows 11 on an Intel or AMD processor from about 2013 or newer.

1. Install [Git](https://git-scm.com/download/win) and clang. In PowerShell:
   ```powershell
   winget install --id Git.Git -e
   winget install --id LLVM.LLVM -e --version 22.1.8
   ```
   Not clang 23.1.0 to 23.1.7: Blood warns that they can make mistakes
2. Install the [Build Tools for Visual Studio 2022](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) with **Desktop development with C++**
3. Install [Blood](https://blood-lang.org) 0.0.29. In PowerShell:
   ```powershell
   curl.exe -fsSLO https://raw.githubusercontent.com/anomalyco/blood/v0.0.29/tools/install/install.ps1
   powershell -ExecutionPolicy Bypass -File install.ps1 -Version 0.0.29
   ```
4. Open a **new** PowerShell window, get Vein and build it
   ```powershell
   git clone -c core.autocrlf=false https://github.com/mohammedshuaau/vein.git
   cd vein
   powershell -ExecutionPolicy Bypass -File scripts\build-win.ps1
   ```
5. Start it
   ```powershell
   build\vein.exe --show
   ```

### Ubuntu and Debian
You need a release that brings clang 19 or newer, and a processor from about 2013 or newer. These very steps were tried on a fresh Ubuntu 26.04.

1. Install the tools and libraries
   ```sh
   sudo apt update
   sudo apt install -y git curl unzip clang libwayland-dev libxcb1-dev libxcb-randr0-dev libxkbcommon-dev \
     libharfbuzz-dev libfreetype-dev libfontconfig-dev mesa-vulkan-drivers
   ```
2. Install [wgpu-native](https://github.com/gfx-rs/wgpu-native) 29, which draws the window
   ```sh
   curl -fsSLO https://github.com/gfx-rs/wgpu-native/releases/download/v29.0.1.1/wgpu-linux-x86_64-release.zip
   sudo unzip -o wgpu-linux-x86_64-release.zip 'lib/*' 'include/*' -d /usr/local
   sudo ldconfig
   ```
3. Install [Blood](https://blood-lang.org). Vein uses version 0.0.29 and fetches it by itself if yours is another one
   ```sh
   curl -fsSL https://blood-lang.org/install.sh | sh
   export PATH="$HOME/.blood/bin:$PATH"
   ```
4. Get Vein and build it
   ```sh
   git clone https://github.com/mohammedshuaau/vein.git
   cd vein
   scripts/build-linux.sh
   ```
5. Start it
   ```sh
   build/vein --show
   ```

### Other Linux
The steps are the same, only the packages have other names. You need git, curl, unzip, clang 19 or newer, a Vulkan driver, and the development files of Wayland (client), xcb, xcb-randr, xkbcommon, HarfBuzz, FreeType and Fontconfig.

### Then
Press **Option-Shift-Space** on a Mac, or **Alt-Shift-Space** on Windows and Linux. To update, run `git pull` in the folder and build again.

## Try these first

| Type | You get |
|---|---|
| `calc` | The calculator, or just type `12*7` |
| `clip:` | What you copied |
| `skin:` | Other looks. Move through them with the arrow keys |
| `day:` | Your tasks, timers and reminders |
| `more:` | Everything else |

## What file search looks at

Switch on **Use Vein's fast file index** in **Settings › Search**, and Vein finds the files in your home folder by name.

- **Cloud and network folders are left out by default**: Google Drive, iCloud Drive, OneDrive, Dropbox and network disks. To have them too, switch on **Include cloud and network folders** in the same place. Vein downloads no files for it
- **Leave out a folder:** open Vein, choose **Exclude Folder from File Index**, and type its path (`~/Archive`) or a name (`build`) that is skipped everywhere
- **Search other places:** choose **Add Folder or Drive to File Index**. From then on only the folders you added are searched, so add `~` as well to keep your home folder
- `node_modules`, caches and whatever `.gitignore` names are skipped by themselves

A cloud app that keeps an ordinary folder with full copies looks like any other folder. Leave it out yourself if you don't want it.

## Make it yours

**A command** is any script with a title. Choose **New Script** in Vein, or start with this:

```python
#!/usr/bin/env python3
# @vein.title Word Count
# @vein.mode compact
# @vein.argument1 { "type": "text", "placeholder": "Text" }
import sys
print(len(sys.argv[1].split()), "words")
```

**An extension** has its own lists, forms and pages. There are [kits](kits) for TypeScript, Python, Rust, Swift, Blood and shell, and [examples](examples/extensions) to copy.

**A skin** is a small JSON file. Take [one of these](examples/skins) and change the colours.

The guides take you through it step by step: **[Making a skin](guides/skins.md)** and **[Making commands and extensions](guides/extensions.md)**.

## Good to know

| | Mac | Windows 11 | Linux |
|---|---|---|---|
| Search, clipboard, notes, AI, extensions, skins | ✓ | ✓ | ✓ |
| Arranging windows | ✓ | ✓ | – |
| Snippets that expand while you type, dragging results out | ✓ | ✓ | – |
| Screenshots | ✓ | Whole screen | With your desktop's tool |
| Dictation | ✓ | ✓ | With whisper.cpp |

- There is no installer, and Vein does not update itself
- **Not tested yet:** dictation with a real voice, expanding snippets and dragging in everyday apps, browser tabs in workspaces, KDE, and Linux outside a virtual machine

## Join in

Ideas, bug reports, skins and code are welcome. [Here is how](CONTRIBUTING.md).

## Licence

[MIT](LICENSE). The icons on Linux come from Google's Material Symbols ([Apache 2.0](src/platform/linux/symbols-licence.txt)), and the words for passphrases from the BIP-39 list ([MIT](src/dev/words-licence.txt)).
