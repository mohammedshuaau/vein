/**
 * Zero-dependency TypeScript kit for building interactive Vein extensions (protocol 1).
 *
 * Uses erasable TypeScript syntax so it runs directly on Node 22.18+, Deno and Bun
 * without a build step, and type-checks strictly under `tsc` or `deno check`.
 * Works identically on macOS, Windows and Linux.
 */
import { mkdirSync } from "node:fs";
import process from "node:process";
import type { Readable, Writable } from "node:stream";

export const PROTOCOL_VERSION = 1;

export type ActionKind = "open" | "reveal" | "copy" | "paste" | "run" | "push";

export interface Action {
  title: string;
  do: ActionKind;
  target: string;
  icon?: string;
}

export interface Item {
  id: string;
  title: string;
  subtitle?: string;
  icon?: string;
  accessory?: string;
  markdown?: string;
  actions?: Action[];
}

export interface ListView {
  view: "list";
  title?: string;
  placeholder?: string;
  empty?: string;
  live?: boolean;
  items: Item[];
}

export interface DetailView {
  view: "detail";
  title?: string;
  markdown: string;
  actions?: Action[];
}

export interface ActionResult {
  message?: string;
  close?: boolean;
  refresh?: boolean;
}

export interface ActionContext {
  command: string;
  itemId: string;
  title: string;
  target: string;
}

export type Reply = ListView | DetailView | ActionResult | void;
export type MaybePromise<T> = T | Promise<T>;

export type CommandHandler = () => MaybePromise<Reply>;
export type QueryHandler = (text: string) => MaybePromise<Reply>;
export type ActionHandler = (ctx: ActionContext) => MaybePromise<Reply>;
export type CloseHandler = (command: string) => MaybePromise<void>;

/** Private folder Vein provides for this extension (`VEIN_DATA`). */
export function dataDir(): string {
  const dir = process.env.VEIN_DATA || ".";
  mkdirSync(dir, { recursive: true });
  return dir;
}

/** Whether Vein is currently drawing in dark appearance. */
export function isDark(): boolean {
  return (process.env.VEIN_DARK ?? "1") === "1";
}

/** Running Vein version string, or empty outside Vein. */
export function veinVersion(): string {
  return process.env.VEIN_VERSION ?? "";
}

/** Current extension name (`VEIN_EXTENSION`). */
export function extensionName(): string {
  return process.env.VEIN_EXTENSION ?? "";
}

/** Writes a line to stderr (saved to `extensions-logs/<name>.log`), never touching stdout. */
export function log(message: string, stderr: Writable = process.stderr): void {
  stderr.write(`${message}\n`);
}

export function openUrl(title: string, target: string, icon?: string): Action {
  return icon ? { title, do: "open", target, icon } : { title, do: "open", target };
}

export function reveal(title: string, target: string, icon?: string): Action {
  return icon ? { title, do: "reveal", target, icon } : { title, do: "reveal", target };
}

export function copyText(title: string, target: string, icon?: string): Action {
  return icon ? { title, do: "copy", target, icon } : { title, do: "copy", target };
}

export function pasteText(title: string, target: string, icon?: string): Action {
  return icon ? { title, do: "paste", target, icon } : { title, do: "paste", target };
}

export function runAction(title: string, target = "", icon?: string): Action {
  return icon ? { title, do: "run", target, icon } : { title, do: "run", target };
}

export function pushView(title: string, target = "", icon?: string): Action {
  return icon ? { title, do: "push", target, icon } : { title, do: "push", target };
}

export function list(options: Omit<ListView, "view">): ListView {
  return {
    view: "list",
    title: options.title ?? "",
    placeholder: options.placeholder ?? "",
    empty: options.empty ?? "",
    live: options.live ?? false,
    items: options.items,
  };
}

export function detail(options: Omit<DetailView, "view">): DetailView {
  return {
    view: "detail",
    title: options.title ?? "",
    markdown: options.markdown,
    actions: options.actions ?? [],
  };
}

export function done(message = "", options?: { close?: boolean; refresh?: boolean }): ActionResult {
  return {
    message,
    close: options?.close ?? false,
    refresh: options?.refresh ?? false,
  };
}

/** A line in Vein's menu: `open` an https address, `run` a command of this extension, or only words. */
export interface MenuLine {
  title: string;
  do?: "open" | "run";
  target?: string;
}

/** The answer of a command that ran by itself. Without `menu` the lines of the last time stay. */
export interface BackgroundResult {
  message?: string;
  menu?: { text?: string; items?: MenuLine[] };
  storage_set?: { key: string; value: string }[];
  storage_del?: string[];
}

export type BackgroundHandler = () => BackgroundResult | Promise<BackgroundResult>;

interface RpcRequest {
  id?: number | string;
  method?: string;
  params?: Record<string, unknown>;
}

/** Routes Vein JSON-RPC requests (`open`, `query`, `action`, `background`, `close`) to handlers. */
export class App {
  private readonly commands = new Map<string, CommandHandler>();
  private readonly queries = new Map<string, QueryHandler>();
  private readonly actions = new Map<string, ActionHandler>();
  private readonly backgrounds = new Map<string, BackgroundHandler>();
  /** Tokens of the services in `sign_in` that the user signed in to, by name. Never log or save them. */
  tokens: Record<string, string> = {};
  private defaultAction: ActionHandler | null = null;
  private closeHandler: CloseHandler | null = null;

  command(name: string, handler: CommandHandler): this {
    this.commands.set(name, handler);
    return this;
  }

  query(command: string, handler: QueryHandler): this {
    this.queries.set(command, handler);
    return this;
  }

  action(command: string, handler: ActionHandler): this {
    this.actions.set(command, handler);
    return this;
  }

  background(command: string, handler: BackgroundHandler): this {
    this.backgrounds.set(command, handler);
    return this;
  }

  onAction(handler: ActionHandler): this {
    this.defaultAction = handler;
    return this;
  }

  onClose(handler: CloseHandler): this {
    this.closeHandler = handler;
    return this;
  }

  async handleRequest(req: RpcRequest): Promise<Record<string, unknown> | null> {
    const method = typeof req.method === "string" ? req.method : "";
    const params = (req.params && typeof req.params === "object" ? req.params : {}) as Record<string, unknown>;
    const cmd = typeof params.command === "string" ? params.command : "";

    if (method === "close") {
      if (this.closeHandler) await this.closeHandler(cmd);
      return null;
    }
    if (method === "open" || method === "background") {
      this.tokens = params.tokens && typeof params.tokens === "object" ? { ...(params.tokens as Record<string, string>) } : {};
    }
    if (method === "background") {
      const bHandler = this.backgrounds.get(cmd);
      if (!bHandler) throw new Error(`Nothing runs in the background for: ${cmd}`);
      return { ...(await bHandler()) };
    }
    if (method === "open") {
      const handler = this.commands.get(cmd);
      if (!handler) throw new Error(`Unknown command: ${cmd}`);
      return normalizeReply(await handler());
    }
    if (method === "query") {
      const text = typeof params.text === "string" ? params.text : "";
      const qHandler = this.queries.get(cmd);
      if (qHandler) return normalizeReply(await qHandler(text));
      const cHandler = this.commands.get(cmd);
      if (cHandler) return normalizeReply(await cHandler());
      throw new Error(`Unknown command: ${cmd}`);
    }
    if (method === "action") {
      const ctx: ActionContext = {
        command: cmd,
        itemId: typeof params.id === "string" ? params.id : "",
        title: typeof params.action === "string" ? params.action : "",
        target: typeof params.target === "string" ? params.target : "",
      };
      const aHandler = this.actions.get(cmd) ?? this.defaultAction;
      if (!aHandler) return { message: "Done", close: false, refresh: false };
      return normalizeReply(await aHandler(ctx));
    }
    throw new Error(`Unknown method: ${method}`);
  }

  async handleLine(line: string, stderr: Writable = process.stderr): Promise<string | null> {
    const trimmed = line.trim();
    if (!trimmed) return null;
    let reqId: number | string | undefined;
    try {
      const parsed: unknown = JSON.parse(trimmed);
      if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) {
        throw new Error("Request must be a JSON object");
      }
      const req = parsed as RpcRequest;
      reqId = req.id;
      const result = await this.handleRequest(req);
      if (reqId === undefined || result === null) return null;
      return JSON.stringify({ jsonrpc: "2.0", id: reqId, result });
    } catch (err: unknown) {
      const message = err instanceof Error ? err.message : String(err);
      log(`vein_ext error: ${message}`, stderr);
      if (reqId === undefined) return null;
      return JSON.stringify({ jsonrpc: "2.0", id: reqId, error: { code: -1, message } });
    }
  }

  async serve(
    stdin: Readable = process.stdin,
    stdout: Writable = process.stdout,
    stderr: Writable = process.stderr,
  ): Promise<void> {
    for await (const line of lines(stdin)) {
      const reply = await this.handleLine(line, stderr);
      if (reply !== null) stdout.write(`${reply}\n`);
    }
  }
}

/** Splits at line feeds only. Node's readline also splits at U+2028 and U+2029, which can stand inside a text. */
async function* lines(input: Readable): AsyncGenerator<string> {
  let rest = "";
  input.setEncoding("utf8");
  for await (const piece of input) {
    const parts = (rest + String(piece)).split("\n");
    rest = parts.pop() ?? "";
    yield* parts;
  }
  if (rest) yield rest;
}

function normalizeReply(reply: Reply): Record<string, unknown> {
  if (!reply) return { message: "", close: false, refresh: false };
  return reply as unknown as Record<string, unknown>;
}
