/* chrome.mjs : les places que Chrome donne aux éléments [id] des petites pages de ce dossier, dans PAGE.txt : « id x y l h », en 64es de pixel.
   À relancer quand une page change : node tests/coeur/horizon/chrome.mjs (Chrome sans fenêtre, profil jetable). */
import { spawn } from "node:child_process";
import { existsSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
const ici = dirname(fileURLToPath(import.meta.url)), attendre = (ms) => new Promise((r) => setTimeout(r, ms));
const profil = mkdtempSync(join(tmpdir(), "horizon-")), env = { ...process.env };
delete env.DISPLAY;
delete env.WAYLAND_DISPLAY;
const chrome = spawn("google-chrome", ["--headless=new", "--disable-gpu", "--no-first-run", "--password-store=basic", "--hide-scrollbars", "--remote-debugging-port=0", `--user-data-dir=${profil}`, "about:blank"], { env, stdio: "ignore" });
for (let i = 0; i < 100 && !existsSync(join(profil, "DevToolsActivePort")); i++) await attendre(100);
const port = readFileSync(join(profil, "DevToolsActivePort"), "utf8").split("\n")[0];
const page = (await (await fetch(`http://127.0.0.1:${port}/json`)).json()).find((x) => x.type === "page"), ws = new WebSocket(page.webSocketDebuggerUrl);
await new Promise((r) => (ws.onopen = r));
let n = 0, chargee = null;
const attendues = new Map();
ws.onmessage = (x) => {
  const m = JSON.parse(x.data);
  if (m.id) attendues.get(m.id)(m.result);
  else if (m.method === "Page.loadEventFired" && chargee) chargee();
};
const cdp = (method, params = {}) => new Promise((r) => { attendues.set(++n, r); ws.send(JSON.stringify({ id: n, method, params })); });
await cdp("Page.enable");
await cdp("Emulation.setDeviceMetricsOverride", { width: 800, height: 600, deviceScaleFactor: 1, mobile: false });
for (const f of readdirSync(ici).filter((f) => f.endsWith(".html")).sort()) {
  const fin = new Promise((r) => (chargee = r));
  await cdp("Page.navigate", { url: "file://" + join(ici, f) });
  await fin;
  await cdp("Runtime.evaluate", { awaitPromise: true, expression: "Promise.all(document.getAnimations().map((a) => a.finished.catch(() => 0)))" });   /* l'état final des animations */
  const r = await cdp("Runtime.evaluate", { returnByValue: true, expression: `[...document.querySelectorAll("[id]")].map(e => { const r = e.getBoundingClientRect();
    return [e.id, ...[r.x + scrollX, r.y + scrollY, r.width, r.height].map(v => Math.round(v * 64))].join(" ") }).join("\\n")` });
  writeFileSync(join(ici, f.replace(".html", ".txt")), r.result.value + "\n");
}
chrome.kill();
await attendre(500);
rmSync(profil, { recursive: true, force: true });
process.exit(0);
