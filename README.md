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

You build it yourself, which takes a few minutes. Install [Blood 0.0.22](https://blood-lang.org), then:

```sh
git clone https://github.com/mohammedshuaau/vein.git
cd vein
```

**Mac** (macOS 15 or newer, with Xcode's command line tools)
```sh
scripts/build-mac.sh
open Vein.app
```

**Windows 11** (with Visual Studio 2022 Build Tools for C++, and clang)
```powershell
powershell -ExecutionPolicy Bypass -File scripts\build-win.ps1
build\vein.exe --show
```

**Linux** (with Clang 19 or newer, and wgpu-native 29 in `/usr/local`. The script names the packages it needs)
```sh
scripts/build-linux.sh
build/vein --show
```

Windows and Linux need a processor from about 2013 or newer.

Then press **Option-Shift-Space** on a Mac, or **Alt-Shift-Space** on Windows and Linux.

## Try these first

| Type | You get |
|---|---|
| `calc` | The calculator, or just type `12*7` |
| `clip:` | What you copied |
| `skin:` | Other looks. Move through them with the arrow keys |
| `day:` | Your tasks, timers and reminders |
| `more:` | Everything else |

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
- Windows warns about Vein, because it is not signed
- **Not tested yet:** dictation with a real voice, expanding snippets and dragging in everyday apps, browser tabs in workspaces, KDE, and Linux outside a virtual machine

## Join in

Ideas, bug reports, skins and code are welcome. [Here is how](CONTRIBUTING.md).

## Licence

[MIT](LICENSE). The icons on Linux come from Google's Material Symbols ([Apache 2.0](src/platform/linux/symbols-licence.txt)), and the words for passphrases from the BIP-39 list ([MIT](src/dev/words-licence.txt)).
