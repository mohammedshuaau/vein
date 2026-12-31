/**
 * Text Tools: live text transformations built with the Vein TypeScript kit.
 * Runs directly on Node 22.18+ (`node main.ts`) with zero dependencies and no build step.
 */
import { Buffer } from "node:buffer";
import { App, copyText, detail, list, pasteText, pushView, type Item } from "./vein_ext.ts";

function toTitle(text: string): string {
  return text.replace(/[\p{L}\p{N}_]\S*/gu, (w) => w.charAt(0).toUpperCase() + w.slice(1).toLowerCase());
}

/** Letters without their accents, such as e for é. In many other scripts such marks are vowels, so there they stay. */
function plain(text: string): string {
  // Signs that only say how an emoji is drawn are seen by nobody, and would stay in an address.
  return text.normalize("NFD").replace(/[\u{FE00}-\u{FE0F}\u{20E3}]/gu, "").replace(/([\p{Script=Latin}\p{Script=Greek}])\p{M}+/gu, "$1").normalize("NFC");
}

function toSlug(text: string): string {
  return plain(text)
    .trim()
    .toLowerCase()
    .replace(/[^\p{L}\p{M}\p{N}]+/gu, "-")
    .replace(/^-+|-+$/g, "");
}

function toCamel(text: string): string {
  const words = plain(text).split(/[^\p{L}\p{M}\p{N}]+/u).filter(Boolean);
  return words
    .map((w, i) => (i === 0 ? w.toLowerCase() : w.charAt(0).toUpperCase() + w.slice(1).toLowerCase()))
    .join("");
}

function transformList(input: string) {
  const sample = input.trim() || "Hello Vein World";
  const isSample = input.trim().length === 0;
  const rows: Array<[string, string, string, string]> = [
    ["upper", "UPPERCASE", sample.toUpperCase(), "🔠"],
    ["lower", "lowercase", sample.toLowerCase(), "🔡"],
    ["title", "Title Case", toTitle(sample), "🏷️"],
    ["slug", "kebab-slug", toSlug(sample), "🔗"],
    ["camel", "camelCase", toCamel(sample), "🐪"],
    ["b64", "Base64", Buffer.from(sample, "utf8").toString("base64"), "📦"],
    ["url", "URL Encoded", encodeURIComponent(sample), "🌐"],
  ];

  const items: Item[] = rows.map(([id, label, value, icon]) => ({
    id,
    title: value,
    subtitle: isSample ? `${label} (sample — type your own text)` : label,
    icon,
    accessory: label,
    actions: [
      copyText(`Copy ${label}`, value),
      pasteText(`Paste ${label}`, value),
      pushView("Inspect All & Stats", `stats:${sample}`),
    ],
  }));

  items.push({
    id: "stats",
    title: "Inspect Text Stats",
    subtitle: `${sample.length} chars · ${sample.split(/\s+/).filter(Boolean).length} words`,
    icon: "📊",
    accessory: "Detail",
    actions: [pushView("Open Stats", `stats:${sample}`), copyText("Copy Input", sample)],
  });

  return list({
    title: "Text Tools",
    placeholder: "Type text to transform",
    empty: "Type anything to transform it.",
    live: true,
    items,
  });
}

const app = new App()
  .command("transform", () => transformList(""))
  .query("transform", (text) => transformList(text))
  .action("transform", (ctx) => {
    const sample = ctx.target.startsWith("stats:") ? ctx.target.slice(6) : ctx.target;
    const words = sample.trim() ? sample.trim().split(/\s+/).length : 0;
    const bytes = Buffer.byteLength(sample, "utf8");
    const markdown = [
      "# Text Stats",
      "",
      `- Characters: ${sample.length}`,
      `- Words: ${words}`,
      `- UTF-8 bytes: ${bytes}`,
      "",
      "## Transforms",
      "",
      "```",
      `UPPER: ${sample.toUpperCase()}`,
      `lower: ${sample.toLowerCase()}`,
      `Title: ${toTitle(sample)}`,
      `slug:  ${toSlug(sample)}`,
      `camel: ${toCamel(sample)}`,
      `b64:   ${Buffer.from(sample, "utf8").toString("base64")}`,
      "```",
    ].join("\n");
    return detail({
      title: "Text Stats",
      markdown,
      actions: [copyText("Copy Original", sample), copyText("Copy Slug", toSlug(sample))],
    });
  });

await app.serve();
