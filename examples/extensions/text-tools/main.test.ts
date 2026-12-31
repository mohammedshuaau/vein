/** Runs Text Tools as Vein does, and looks at what it offers for words of many scripts. `node --test main.test.ts` */
import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import { test } from "node:test";

/** The slug and the camelCase that Text Tools shows for this text. */
function offered(text: string): [string, string] {
  const ask = { jsonrpc: "2.0", id: 1, method: "action", params: { command: "transform", target: `stats:${text}`, action: "push" } };
  const run = spawnSync(process.execPath, [fileURLToPath(new URL("./main.ts", import.meta.url))], { input: JSON.stringify(ask) + "\n", encoding: "utf8" });
  const said = JSON.stringify(JSON.parse(run.stdout.trim()).result);
  const line = (name: string) => new RegExp(`${name}:\\s+(.*?)\\\\n`).exec(said)?.[1] ?? "";
  return [line("slug"), line("camel")];
}

test("accents go, and marks that are vowels stay", () => {
  assert.deepEqual(offered("Crème Brûlée 2"), ["creme-brulee-2", "cremeBrulee2"]);
  assert.deepEqual(offered("I ❤️ tea 1️⃣"), ["i-tea-1", "iTea1"]);
  for (const [text, slug] of [["ދިވެހި ބަސް", "ދިވެހި-ބަސް"], ["हिन्दी भाषा", "हिन्दी-भाषा"], ["ガス バス", "ガス-バス"], ["한국어", "한국어"], ["Йога", "йога"]]) {
    assert.equal(offered(text)[0], slug);
  }
});
