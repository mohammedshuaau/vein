# Making commands and extensions

There are two ways to add something to Vein:

| | You write | Good for |
|---|---|---|
| **Command** | One script, in any language | Doing one thing: count words, start a timer, ask a server |
| **Extension** | A small program and a `vein.json` | Lists, forms and pages of your own |

Start with a command. Most ideas never need more.

## A command

In Vein, open **Scripts** and choose **New Script**. Or save a file in the `scripts` folder, which **Open Scripts Folder** shows you.

```python
#!/usr/bin/env python3
# @vein.title Word Count
# @vein.mode compact
# @vein.icon 🔢
# @vein.argument1 { "type": "text", "placeholder": "Text" }
import sys
print(len(sys.argv[1].split()), "words")
```

Open Vein, type `word count`, and it is there. The lines with `@vein.` describe it:

| Line | What it does |
|---|---|
| `title` | The name. The only one you need |
| `mode` | Where the output goes. `compact`: the last line, in Vein. `full`: a page. `silent`: a short message after Vein closes. `inline`: beside the title |
| `icon`, `description`, `keywords` | How it looks, and what else finds it |
| `argument1` to `argument3` | What to ask for: `type` is `text`, `dropdown` or `password`, with a `placeholder`, and `"optional": true` if it may stay empty |
| `needsConfirmation` | `true` asks before each run |
| `refreshTime` | How often an `inline` command updates, such as `5m` |

- What the user types arrives as separate arguments
- End with exit code 0 when it worked. Otherwise Vein shows the last line as the error
- A command may take two minutes
- Scripts made for Raycast work too: `@raycast.` means the same as `@vein.`

More to copy: [`examples/scripts`](../examples/scripts).

## An extension

An extension is a folder with two files. In Vein, **Open Extensions Folder** shows where it goes.

**`vein.json`** says what it is:

```json
{
  "name": "greetings",
  "title": "Greetings",
  "version": "1.0.0",
  "protocol": 1,
  "icon": "👋",
  "run": ["python3", "main.py"],
  "commands": [{ "name": "hello", "title": "Greetings", "description": "Says hello in a few ways" }],
  "permissions": ["clipboard:write"]
}
```

**`main.py`** does the work. Copy [`vein_ext.py`](../kits/python/vein_ext.py) beside it, and you never have to write JSON:

```python
import vein_ext

app = vein_ext.App()

@app.command("hello")
def hello():
    return vein_ext.ListView(
        placeholder="Filter greetings",
        items=[
            vein_ext.Item(id="1", title="Good morning", icon="☀️", actions=[vein_ext.copy_text("Copy", "Good morning")]),
            vein_ext.Item(id="2", title="Good night", icon="🌙", actions=[vein_ext.copy_text("Copy", "Good night")]),
        ],
    )

app.serve()
```

Open Vein, type `greetings`, and press Return. Vein asks once whether it may run.

### Pick your language

| Kit | |
|---|---|
| [Python](../kits/python) | The most complete. Start here if you are not sure |
| [TypeScript](../kits/typescript) | Lists and pages, runs directly with Node, Deno or Bun |
| [Swift](../kits/swift), [Rust](../kits/rust), [Blood](../kits/blood), [Shell](../kits/shell) | Small helpers for writing answers |

Any other language works as well. Vein sends one line of JSON and reads one line back:

```
-> {"jsonrpc":"2.0","id":1,"method":"open","params":{"command":"hello"}}
<- {"jsonrpc":"2.0","id":1,"result":{"view":"list","items":[{"id":"1","title":"Good morning"}]}}
```

### What you can show

- **`list`** and **`grid`**: results with actions. With `"live": true` you are asked while the user types
- **`detail`**: a page in Markdown
- **`form`**: fields to fill in

### What an action can do

`copy`, `paste`, `open` and `reveal` are done by Vein. `run` calls your program again, and `push` opens another page.

### Permissions

Name what you need, and only that. The user sees the list before the first run.

| Permission | For |
|---|---|
| `clipboard:write`, `clipboard:read` | Copying and pasting, or reading what was copied |
| `network:example.com` | Going online |
| `files:~/Notes` | A folder of the user |
| `run` | Starting other programs |
| `notify` | Short messages |

On a Mac the system holds an extension to this list, unless it asks for `run`. On Windows and Linux it does not.

### Good to know

- **Do not print.** Standard output belongs to Vein. Write notes to standard error, and find them in the `extensions-logs` folder
- **Save only in the folder that `VEIN_DATA` names.** A changed file beside your code makes Vein ask for permission again
- **`open` can come more than once.** Your program ends after a minute without work and starts again when it is needed
- **Answer within ten seconds**
- **Something is wrong?** **Extension Developer Mode** shows the last messages and the log

Four complete examples are in [`examples/extensions`](../examples/extensions).

## Before you share it

1. Raise `version` when you change something, and keep `name` as it is
2. Let Vein check the folder:

```sh
build/vein --check-extension path/to/greetings
```

3. Put the folder into a Git repository. Others choose **Install Extension** and paste its address
4. If you like, **Sign an Extension** adds a signature, so that updates can only come from you
