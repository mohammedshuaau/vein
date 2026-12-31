# The TypeScript kit

For extensions in TypeScript, on Mac, Windows and Linux. One file, no `node_modules`, no build step. It runs as it is on Node 22.18 or newer, Deno and Bun.

## Quick start
Copy [`vein_ext.ts`](vein_ext.ts) into your extension folder beside `vein.json` and `main.ts`, and set `"run": ["node", "main.ts"]` in `vein.json`.

```ts
import { App, copyText, detail, list, pushView } from "./vein_ext.ts";

const app = new App()
  .command("hello", () =>
    list({
      title: "Hello",
      placeholder: "Filter greetings",
      items: [
        {
          id: "1",
          title: "Good morning",
          subtitle: "Greeting",
          icon: "☀️",
          actions: [
            copyText("Copy", "Good morning"),
            pushView("Read Details", "detail:1"),
          ],
        },
      ],
    }),
  )
  .action("hello", () =>
    detail({ title: "Good morning", markdown: "# Good morning\n\nHave a calm day." }),
  );

await app.serve();
```

See the complete example in [`examples/extensions/text-tools`](../../examples/extensions/text-tools).

## API
| Name | Purpose |
|---|---|
| `App` | Registers `.command(name, fn)`, `.query(cmd, fn)`, `.action(cmd, fn)`, `.onAction(fn)`, `.onClose(fn)`, and runs `await app.serve()` (sync or async handlers) |
| `list`, `detail`, `done` | Typed builders for views and action outcomes |
| `openUrl`, `reveal`, `copyText`, `pasteText`, `runAction`, `pushView` | Action builders |
| `.background(cmd, fn)`, `BackgroundResult`, `MenuLine` | What a command with `every` does when it runs by itself, and its lines in Vein's menu |
| `app.tokens` | Tokens of services the user signed in to. Never log or save them |
| `dataDir()`, `isDark()`, `veinVersion()`, `extensionName()`, `log(msg)` | Environment helpers (always use `log` instead of `console.log`, because `stdout` carries JSON-RPC) |

## Test
```sh
node --test kits/typescript/vein_ext.test.ts
deno check kits/typescript/vein_ext.ts kits/typescript/vein_ext.test.ts
```
