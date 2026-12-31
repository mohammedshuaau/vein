import assert from "node:assert/strict";
import { mkdtempSync, rmSync, existsSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import process from "node:process";
import { PassThrough, Readable, Writable } from "node:stream";
import test from "node:test";
import {
  App,
  copyText,
  dataDir,
  detail,
  done,
  list,
  openUrl,
  pasteText,
  pushView,
  reveal,
  runAction,
} from "./vein_ext.ts";

function makeApp(): { app: App; closed: string[] } {
  const closed: string[] = [];
  const app = new App()
    .command("tools", () =>
      list({
        title: "Text Tools",
        placeholder: "Type text to transform",
        live: true,
        items: [
          {
            id: "upper",
            title: "UPPERCASE",
            subtitle: "Convert text",
            icon: "🔤",
            actions: [
              copyText("Copy", "HELLO"),
              pushView("Stats", "stats:hello"),
              runAction("Save", "save:hello"),
            ],
          },
        ],
      }),
    )
    .query("tools", (text) =>
      list({
        title: "Text Tools",
        live: true,
        items: text ? [{ id: "upper", title: text.toUpperCase() }] : [],
      }),
    )
    .action("tools", async (ctx) => {
      if (ctx.target.startsWith("stats:")) {
        return detail({
          title: "Stats",
          markdown: `# Stats\n\n- Length: ${ctx.target.length}`,
          actions: [copyText("Copy", ctx.target)],
        });
      }
      if (ctx.target.startsWith("save:")) {
        return done("Saved", { refresh: true });
      }
      throw new Error("Bad target");
    })
    .onClose((cmd) => {
      closed.push(cmd);
    });
  return { app, closed };
}

test("handles open, live query, async detail push, action result and close", async () => {
  const { app, closed } = makeApp();
  const err = new PassThrough();
  let errOut = "";
  err.on("data", (c: Buffer) => {
    errOut += c.toString("utf8");
  });

  const r1 = JSON.parse((await app.handleLine('{"jsonrpc":"2.0","id":1,"method":"open","params":{"command":"tools"}}', err))!);
  assert.equal(r1.id, 1);
  assert.equal(r1.result.view, "list");
  assert.equal(r1.result.live, true);
  assert.equal(r1.result.items[0].actions[0].do, "copy");

  const r2 = JSON.parse((await app.handleLine('{"jsonrpc":"2.0","id":2,"method":"query","params":{"command":"tools","text":"vein"}}', err))!);
  assert.equal(r2.result.items[0].title, "VEIN");

  const r3 = JSON.parse(
    (await app.handleLine(
      '{"jsonrpc":"2.0","id":3,"method":"action","params":{"command":"tools","id":"upper","action":"Stats","target":"stats:hello"}}',
      err,
    ))!,
  );
  assert.equal(r3.result.view, "detail");
  assert.match(r3.result.markdown, /# Stats/);

  const r4 = JSON.parse(
    (await app.handleLine(
      '{"jsonrpc":"2.0","id":4,"method":"action","params":{"command":"tools","id":"upper","action":"Save","target":"save:hello"}}',
      err,
    ))!,
  );
  assert.deepEqual(r4.result, { message: "Saved", close: false, refresh: true });

  assert.equal(await app.handleLine('{"jsonrpc":"2.0","method":"close","params":{"command":"tools"}}', err), null);
  assert.deepEqual(closed, ["tools"]);
  assert.equal(errOut, "");
});

test("returns JSON-RPC errors cleanly and ignores invalid lines without id", async () => {
  const { app } = makeApp();
  const err = new PassThrough();
  let errOut = "";
  err.on("data", (c: Buffer) => {
    errOut += c.toString("utf8");
  });

  const r = JSON.parse((await app.handleLine('{"jsonrpc":"2.0","id":7,"method":"open","params":{"command":"nope"}}', err))!);
  assert.equal(r.id, 7);
  assert.match(r.error.message, /Unknown command/);
  assert.match(errOut, /Unknown command/);

  assert.equal(await app.handleLine("broken json", err), null);
  assert.equal(await app.handleLine("   ", err), null);
});

test("serve streams multiple newline-delimited messages", async () => {
  const { app, closed } = makeApp();
  const inp = new PassThrough();
  const out = new PassThrough();
  const err = new PassThrough();
  let output = "";
  out.on("data", (c: Buffer) => {
    output += c.toString("utf8");
  });

  inp.write('{"jsonrpc":"2.0","id":1,"method":"open","params":{"command":"tools"}}\n');
  inp.write('{"jsonrpc":"2.0","method":"close","params":{"command":"tools"}}\n');
  inp.end();
  await app.serve(inp, out, err);

  const lines = output.trim().split("\n");
  assert.equal(lines.length, 1);
  assert.equal(JSON.parse(lines[0]).id, 1);
  assert.deepEqual(closed, ["tools"]);
});

test("env helpers and action builders work cleanly", () => {
  const tmp = mkdtempSync(join(tmpdir(), "vein-ts-kit-"));
  const old = process.env.VEIN_DATA;
  process.env.VEIN_DATA = join(tmp, "nested");
  try {
    const dir = dataDir();
    assert.equal(existsSync(dir), true);
  } finally {
    if (old === undefined) delete process.env.VEIN_DATA;
    else process.env.VEIN_DATA = old;
    rmSync(tmp, { recursive: true, force: true });
  }

  assert.equal(openUrl("Open", "https://example.com").do, "open");
  assert.equal(reveal("Show", "/tmp").do, "reveal");
  assert.equal(pasteText("Paste", "hi").do, "paste");
});

test("a command in the background gets tokens and answers with menu lines", async () => {
  const app = new App();
  app.background("check", () => ({ message: app.tokens.hub ?? "none", menu: { text: "1", items: [{ title: "First", do: "open", target: "https://example.org/1" }] } }));
  const ask = { jsonrpc: "2.0", id: 7, method: "background", params: { command: "check", tokens: { hub: "t" } } };
  const said = JSON.parse((await app.handleLine(JSON.stringify(ask))) ?? "");
  assert.equal(said.result.message, "t");
  assert.equal(said.result.menu.items[0].title, "First");
  const again = JSON.parse((await app.handleLine(JSON.stringify({ ...ask, params: { command: "check" } }))) ?? "");
  assert.equal(again.result.message, "none");
});

test("a request is one line, whatever stands in its text", async () => {
  const app = new App();
  app.query("go", (text) => ({ message: text }));
  const text = "a\u2028b\u2029c";
  const said: string[] = [];
  const ask = `${JSON.stringify({ jsonrpc: "2.0", id: 1, method: "query", params: { command: "go", text } })}\n`;
  const out = new Writable({ write(piece, _coding, done) { said.push(String(piece)); done(); } });
  // In pieces, as a pipe gives them.
  await app.serve(Readable.from([Buffer.from(ask.slice(0, 20)), Buffer.from(ask.slice(20))]), out);
  assert.equal(said.length, 1);
  assert.equal(JSON.parse(said[0]).result.message, text);
});
