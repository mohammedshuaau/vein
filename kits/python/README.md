# The Python kit

For extensions in Python 3.10 or newer, on Mac, Windows and Linux. One file, nothing to install.

## Quick start
Copy [`vein_ext.py`](vein_ext.py) into your extension folder beside `vein.json` and `main.py` (or install it with `pip install -e kits/python`).

```python
import vein_ext

app = vein_ext.App()

@app.command("hello")
def open_hello():
    return vein_ext.ListView(
        title="Hello",
        placeholder="Filter greetings",
        items=[
            vein_ext.Item(
                id="1",
                title="Good morning",
                subtitle="Greeting",
                icon="☀️",
                actions=[
                    vein_ext.copy_text("Copy", "Good morning"),
                    vein_ext.push_view("Read Details", "detail:1"),
                ],
            )
        ],
    )

@app.action("hello")
def on_action(ctx: vein_ext.ActionContext):
    return vein_ext.DetailView(title="Good morning", markdown="# Good morning\n\nHave a calm day.")

app.serve()
```

That is a whole extension. Bigger ones are in [`examples/extensions/quick-notes`](../../examples/extensions/quick-notes) and [`examples/extensions/api-playground`](../../examples/extensions/api-playground).

## API
| Name | Purpose |
|---|---|
| `App` | Registers `@app.command(name)`, `@app.query(cmd)`, `@app.action(cmd?)`, `@app.submit(cmd?)`, `@app.on_close`, exposes `app.prefs` / `app.storage`, and runs `app.serve()` |
| `@app.background(cmd)`, `BackgroundResult`, `MenuLine` | What a command with `every` does when it runs by itself, and its lines in Vein's menu |
| `app.tokens`, `needed_folder(name)` | Tokens of services the user signed in to, and the folder of an extension named under `needs` |
| `ListView`, `GridView`, `DetailView`, `FormView`, `FormField`, `Choice`, `Item`, `ActionResult` | Views and outcomes returned from handlers. `FormView(form="edit")` names a form, and `ctx.form` in `@app.submit` says which one came back (with optional `storage_set` / `storage_del`) |
| `open_url`, `reveal`, `copy_text`, `paste_text`, `run_action`, `push_view` | Action builders |
| `data_dir()`, `prefs_file()`, `storage_file()`, `is_dark()`, `vein_version()`, `extension_name()`, `log(msg)` | Environment helpers (use `log` and never `print`: Vein listens to standard output and takes every word literally) |

## Test
```sh
python3 -m unittest kits/python/test_vein_ext.py
```
