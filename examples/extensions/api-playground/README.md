# API Playground

Save the HTTP requests you send all the time, and send them from Vein. It is also our largest example: lists, forms, pages, preferences and storage in one folder, with Python 3.10 and nothing to install.

What you can learn from it:

- **Several commands** in one extension, and `vein://` links to them
- **Lists that filter while you type**, forms with choices, and pages with coloured code
- **`{param}` in an address** turns into a form that asks for it
- **Pasting `curl`**: a whole command goes into **Import / Run from curl**, or into the address field. It is read, never run
- **Preferences** and both kinds of storage
- **Asking first** before something is deleted, and being careful about where a request goes

Smaller examples: [`blood-reference`](../blood-reference/vein.json) without a kit, [`quick-notes`](../quick-notes/vein.json) in Python, [`text-tools`](../text-tools/vein.json) in TypeScript.

## Try it

1. Open Vein → **Extensions** → **Install Extension**, and enter the path to `examples/extensions/api-playground` (or copy this folder into Vein's `extensions/` directory).
2. Run **API Playground** (or open a deep link such as `vein://ext/api-playground/endpoints`, `vein://ext/api-playground/new`, `vein://ext/api-playground/quick`, or `vein://ext/api-playground/curl`).
3. Review and approve the declared permissions (`network:*` and `clipboard:write`) on first run.
4. Select an endpoint and press **Return** to send it, or open its actions to:
   - **Send Request** / **Fill Params & Send** (when the URL contains `{param}` placeholders)
   - **Customize & Send** (one-off tweak without changing the saved endpoint)
   - **Copy as curl** (POSIX-safe single-quoted command with sensitive headers redacted)
   - **Edit Endpoint**, **Duplicate Endpoint**, or **Delete Endpoint** (asks for confirmation first)
   - **Copy Deep Link** (`vein://ext/api-playground/endpoints`)

Opening the list or typing in it sends nothing. A request goes out when you send it.

## Preferences

Configure via Vein → **Extensions** → **Extension Preferences** → **API Playground**:

| Preference | Default | Purpose |
|---|---|---|
| `timeout_s` | `5` | How long connecting may take in seconds, and the whole answer, from `1` to `8`. Vein itself ends a request of an extension after 10 s |
| `default_base_url` | *(empty)* | Optional base URL prefix for relative endpoint paths like `/health` |
| `allow_localhost` | `no` | Set to `yes` only when you want to test local development servers on `127.0.0.1`, `::1`, or `localhost` |

## What it is careful about

- **Only `http` and `https`**, with the usual methods, and no passwords inside an address
- **It looks where a name really leads** before a request leaves. Your home network and a cloud's inner addresses are refused, and it connects to exactly the address it checked. Your own computer is allowed only with `allow_localhost`
- **It follows no redirects.** It shows you where one leads, and you decide. Proxy settings of the system are ignored
- **Headers that carry secrets are blacked out** when you copy or view a request. What you save stands in a file on your computer, so keep no important keys in it
- **It stays small.** An answer may have 64 KB, a request 32 KB, and you can save 50 of them. A file it cannot read is set aside and never thrown away

## Files

| File | Role |
|---|---|
| [`vein.json`](vein.json) | Extension manifest, commands, permissions, and preferences |
| [`main.py`](main.py) | JSON-RPC handlers (`endpoints`, `new`, `quick`, `curl`), forms, actions, and confirmation flow |
| [`http_client.py`](http_client.py) | Careful HTTP client, header parser, `curl` exporter, and Markdown formatter |
| [`store.py`](store.py) | Private files, written whole, and unreadable ones kept, and `kv.json` summaries |
| [`vein_ext.py`](vein_ext.py) | A copy of the [Python kit](../../../kits/python/vein_ext.py) |
| [`test_api_playground.py`](test_api_playground.py) | Unit, security/SSRF, live loopback HTTP, storage, and subprocess JSON-RPC tests |

## Tests

Run the full test suite (warnings as errors, no bytecode files left behind):

```sh
PYTHONDONTWRITEBYTECODE=1 python3 -W error -m unittest discover -s examples/extensions/api-playground -v
```

These tests also run automatically as part of [`scripts/finish.sh`](../../../scripts/finish.sh).
