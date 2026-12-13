// Takes the pictures on the Help page from the app itself, running in a browser with its built-in
// stand-in engine and made-up accounts, so no real address or email ever appears in them.
//
//   node scripts/capture-help-screenshots.mjs
//
// Needs Google Chrome (or set CHROME_PATH). Uses only Node's own fetch and WebSocket (Node 22 or
// later) to drive Chrome, so nothing extra has to be installed. Writes src/help/*.webp.

import { spawn } from "node:child_process";
import { existsSync, mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const appFolder = join(dirname(fileURLToPath(import.meta.url)), "..");
const outputFolder = join(appFolder, "src", "help");
const vitePort = 5187;
const debuggingPort = 9337;
const appAddress = `http://localhost:${vitePort}/`;

const chromeCandidates = [
  process.env.CHROME_PATH,
  "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
  "/usr/bin/google-chrome",
  "/usr/bin/chromium",
  "C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe",
].filter(Boolean);
const chromePath = chromeCandidates.find((candidate) => existsSync(candidate));
if (!chromePath) throw new Error("Google Chrome was not found; set CHROME_PATH.");

// Made-up accounts and settings shown in every picture.
const demoSettings = {
  masterAccount: "alex-outlook",
  accounts: [
    { name: "alex-outlook", emailAddress: "alex@outlook.example", provider: "outlook", accountType: "outlook", providerSettings: {} },
    { name: "alex-gmail", emailAddress: "alex@gmail.example", provider: "gmail", accountType: "gmail", providerSettings: {} },
    { name: "alex-company", emailAddress: "alex@company.example", provider: "outlook", accountType: "outlook", providerSettings: {} },
  ],
  duplicatesFolderName: "Cleanup",
  duplicatesInMasterAccount: true,
  protectedSenders: ["boss@work.example", "family.example"],
  protectFlaggedEmails: true,
  verificationCodeMaximumAgeDays: 7,
  gemini: { enabled: true, model: "gemini-flash-latest", apiKeyEnvironmentVariable: "GEMINI_API_KEY", maximumCharactersPerMessage: 4000, smartMatchLevel: 70 },
  microsoft: { applicationClientIdentifier: "0f1e2d3c-4b5a-4968-8778-695a4b3c2d1e", tenant: "common" },
  batchWindow: "week",
  resultsPerPage: 20,
  matchThreshold: 90,
  rules: [
    {
      name: "Shop newsletters",
      enabled: true,
      accounts: [],
      conditions: [
        { field: "sender", value: "news@shop.example, deals@store.example" },
        { field: "olderThanDays", value: "14" },
      ],
      action: "archive",
      folder: "",
      stopProcessing: true,
    },
    { name: "Receipts", enabled: true, accounts: ["alex-gmail"], conditions: [{ field: "subject", value: "receipt, your order" }], action: "move", folder: "Receipts", stopProcessing: true },
    { name: "School updates", enabled: false, accounts: [], conditions: [{ field: "sender", value: "school.example" }], action: "junk", folder: "", stopProcessing: false },
  ],
};

const wait = (milliseconds) => new Promise((resolve) => setTimeout(resolve, milliseconds));

async function waitForAddress(address, attempts = 100) {
  for (let attempt = 0; attempt < attempts; attempt++) {
    try {
      const response = await fetch(address);
      if (response.ok) return response;
    } catch {
      // Not up yet.
    }
    await wait(200);
  }
  throw new Error(`${address} did not start`);
}

const vite = spawn("npx", ["vite", "--port", String(vitePort), "--strictPort"], { cwd: appFolder, stdio: "ignore", shell: process.platform === "win32" });
const profileFolder = mkdtempSync(join(tmpdir(), "email-cleaner-help-"));
const chrome = spawn(chromePath, [
  "--headless=new",
  `--remote-debugging-port=${debuggingPort}`,
  `--user-data-dir=${profileFolder}`,
  "--hide-scrollbars",
  "--force-color-profile=srgb",
  "--no-first-run",
  "--no-default-browser-check",
  "about:blank",
], { stdio: "ignore" });

let socket;
try {
  await waitForAddress(appAddress);
  const version = await (await waitForAddress(`http://127.0.0.1:${debuggingPort}/json/version`)).json();
  socket = new WebSocket(version.webSocketDebuggerUrl);
  await new Promise((resolve, reject) => {
    socket.onopen = resolve;
    socket.onerror = reject;
  });

  let nextIdentifier = 1;
  const pending = new Map();
  socket.onmessage = (event) => {
    const message = JSON.parse(event.data);
    const waiting = pending.get(message.id);
    if (!waiting) return;
    pending.delete(message.id);
    if (message.error) waiting.reject(new Error(message.error.message));
    else waiting.resolve(message.result);
  };
  let sessionId;
  const send = (method, params = {}) =>
    new Promise((resolve, reject) => {
      const id = nextIdentifier++;
      pending.set(id, { resolve, reject });
      socket.send(JSON.stringify({ id, method, params, ...(sessionId ? { sessionId } : {}) }));
    });

  const { targetId } = await send("Target.createTarget", { url: "about:blank" });
  ({ sessionId } = await send("Target.attachToTarget", { targetId, flatten: true }));
  await send("Page.enable");
  await send("Runtime.enable");
  await send("Emulation.setEmulatedMedia", { features: [{ name: "prefers-color-scheme", value: "light" }] });

  const setViewport = (width, height) => send("Emulation.setDeviceMetricsOverride", { width, height, deviceScaleFactor: 2, mobile: false });

  const evaluate = async (expression) => {
    const result = await send("Runtime.evaluate", { expression, awaitPromise: true, returnByValue: true });
    if (result.exceptionDetails) throw new Error(`${expression}\n${result.exceptionDetails.exception?.description ?? result.exceptionDetails.text}`);
    return result.result.value;
  };

  // Helpers inside the page: find elements by their text, and measure several of them together.
  const pageHelpers = `
    window.helpFind = (selector, text) => [...document.querySelectorAll(selector)].find((element) => element.textContent.includes(text));
    window.helpCard = (title) => window.helpFind(".card-title", title)?.closest(".card");
    window.helpClick = (selector, text) => {
      const element = window.helpFind(selector, text);
      if (!element) throw new Error("Nothing to click: " + selector + " " + text);
      element.click();
    };
    window.helpBounds = (elements) => {
      elements = elements.filter(Boolean);
      if (elements.length === 0) throw new Error("Nothing to capture");
      elements[0].scrollIntoView({ block: "start" });
      const content = document.querySelector(".content");
      if (content) content.scrollTop -= 16;
      const rectangles = elements.map((element) => element.getBoundingClientRect());
      const left = Math.min(...rectangles.map((rectangle) => rectangle.left));
      const top = Math.min(...rectangles.map((rectangle) => rectangle.top));
      const right = Math.max(...rectangles.map((rectangle) => rectangle.right));
      const bottom = Math.max(...rectangles.map((rectangle) => rectangle.bottom));
      return { left, top, right, bottom };
    };
  `;

  const loadApp = async () => {
    await send("Page.navigate", { url: appAddress });
    await wait(1500);
    await evaluate(pageHelpers);
  };

  mkdirSync(outputFolder, { recursive: true });
  const save = async (name, clip) => {
    const shot = await send("Page.captureScreenshot", { format: "webp", quality: 85, clip: { ...clip, scale: 1 } });
    writeFileSync(join(outputFolder, `${name}.webp`), Buffer.from(shot.data, "base64"));
    console.log(`Saved ${name}.webp`);
  };
  // Captures the given elements (a page expression returning an array) with a margin around them.
  const capture = async (name, elementsExpression, margin = 12, settle = 300) => {
    await wait(settle);
    const bounds = await evaluate(`window.helpBounds(${elementsExpression})`);
    await wait(settle ? 150 : 30);
    const again = await evaluate(`(() => { const r = ${elementsExpression}.filter(Boolean).map((e) => e.getBoundingClientRect()); return { left: Math.min(...r.map((x) => x.left)), top: Math.min(...r.map((x) => x.top)), right: Math.max(...r.map((x) => x.right)), bottom: Math.max(...r.map((x) => x.bottom)) }; })()`);
    const area = again ?? bounds;
    await save(name, {
      x: Math.max(0, area.left - margin),
      y: Math.max(0, area.top - margin),
      width: area.right - area.left + margin * 2,
      height: area.bottom - area.top + margin * 2,
    });
  };
  const click = (selector, text) => evaluate(`window.helpClick(${JSON.stringify(selector)}, ${JSON.stringify(text)})`);

  // Seed the made-up settings, then load the app with them.
  await setViewport(1240, 780);
  await send("Page.navigate", { url: appAddress });
  await wait(1000);
  await evaluate(`localStorage.clear(); localStorage.setItem("email-cleaner-preview-settings", ${JSON.stringify(JSON.stringify(demoSettings))}); localStorage.setItem("email-cleaner-period", "all");`);
  await loadApp();

  // The whole window, on the Clean page.
  await save("clean", { x: 0, y: 0, width: 1240, height: 780 });

  // The menu, with Settings open.
  await click(".navigation-item", "Settings");
  await wait(200);
  await capture("sidebar", `[document.querySelector(".brand"), document.querySelector(".navigation")]`);

  await setViewport(1280, 1500);
  await click(".navigation-item", "Accounts");
  await capture("accounts", `[document.querySelector(".page-header"), document.querySelector(".accounts-layout")]`);
  await capture("microsoft", `[window.helpCard("Microsoft sign-in")]`);

  await click(".account-item", "alex@company.example");
  await wait(200);
  await click(".connection-tester button", "Sign in and test");
  // The stand-in shows the Microsoft code after 0.6 seconds and finishes at 1.5 seconds.
  await wait(750);
  await capture("sign-in", `[document.querySelector(".account-editor")]`, 12, 0);
  await wait(1500);

  await click(".account-item", "alex@outlook.example");
  await wait(200);
  await click(".account-editor .tabs button, .account-editor button", "Advanced");
  await capture("advanced", `[document.querySelector(".account-editor")]`);
  await click(".account-editor .tabs button, .account-editor button", "Basic");

  await click(".navigation-item", "Cleaning rules");
  await capture("duplicates", `[window.helpCard("Duplicates")]`);
  await capture("batches", `[window.helpCard("Batches")]`);
  await click(".disclosure button, button", "Phrases that mark a verification code");
  await capture("codes", `[window.helpCard("Verification codes")]`);
  await capture("protect", `[window.helpCard("Emails to never clean")]`);
  await capture("folders", `[window.helpCard("Folders to skip")]`);
  await click(".rule-title", "Shop newsletters");
  await wait(200);
  await click(".rule-footer button", "Test");
  await wait(2200);
  await capture("rules", `[window.helpCard("Rules")]`);

  await click(".navigation-item", "Smart matching");
  await capture("smart", `[document.querySelector(".page-header"), ...document.querySelectorAll(".page > .card")]`);

  // An unsaved change brings up the bar at the bottom.
  await setViewport(1240, 780);
  await evaluate(`(() => { const input = [...document.querySelectorAll("input.number")][0]; const setter = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, "value").set; setter.call(input, "60"); input.dispatchEvent(new Event("input", { bubbles: true })); })()`);
  await wait(300);
  await capture("save-bar", `[document.querySelector(".save-bar")]`, 0);
  await click(".save-bar button", "Discard");

  // A preview at work, then its results.
  await setViewport(1280, 1500);
  await click(".navigation-item", "Clean");
  await wait(500);
  await click(".hero-buttons button", "Preview");
  await wait(3600);
  await capture("preview-running", `[document.querySelector(".run-card")]`);
  await wait(9500);
  await evaluate(`document.querySelectorAll(".entry")[6].querySelector(".ignore-row input").click()`);
  await wait(1500);
  await capture("preview-results", `[document.querySelectorAll(".entry")[5], document.querySelectorAll(".entry")[6]]`);

  // Clean right after the preview moves what it found.
  await click(".hero-buttons button", "Clean mailboxes");
  await wait(1500);
  await capture("cleaned", `[document.querySelector(".run-card")]`);
  await capture("history", `[window.helpCard("History")]`);

  await click(".navigation-item", "Move back");
  await wait(800);
  await evaluate(`[...document.querySelectorAll(".moved-item input")].slice(1, 4).forEach((box) => box.click())`);
  await wait(300);
  await capture("move-back", `[document.querySelector(".page-header"), document.querySelector(".move-back-toolbar"), ...[...document.querySelectorAll(".moved-item")].slice(0, 5)]`);
} finally {
  socket?.close();
  chrome.kill();
  vite.kill();
  await wait(500);
  rmSync(profileFolder, { recursive: true, force: true });
}
