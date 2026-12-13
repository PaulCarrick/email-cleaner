// Talks to the Tauri shell, which runs the C++ engine. In a plain browser (for design work)
// a small in-memory stand-in is used instead, so every screen can be previewed.

import { invoke } from "@tauri-apps/api/core";
import { listen, type UnlistenFn } from "@tauri-apps/api/event";

export interface EngineResult {
  exit_code: number;
  standard_output: string;
  standard_error: string;
}

export interface EngineLine {
  stream_identifier: string;
  line: string;
  is_error: boolean;
}

export interface RunSummary {
  runIdentifier: string;
  movedCount: number;
  restoredCount: number;
}

export interface PreviewCopy {
  account: string;
  accountAddress: string;
  sender: string;
  subject: string;
  folder: string;
  received: string;
  kept: boolean;
  // For copies that move: how much of the body matches the kept copy, 0 to 100.
  matchPercent?: number;
  // For rule matches: the rule, its action and, for Move, the folder.
  ruleName?: string;
  action?: "move" | "delete" | "archive" | "junk";
  destinationFolder?: string;
}

export interface PreviewGroup {
  accounts: string[];
  bodyLines: string[];
  copies: PreviewCopy[];
}

export interface PreviewResult {
  duplicateGroups: PreviewGroup[];
  duplicateCount: number;
  verificationCodes: PreviewCopy[];
  moveCount: number;
}

export type JobState = "idle" | "starting" | "connecting" | "running" | "pausing" | "paused" | "moving" | "finished" | "failed";

export interface JobStatus {
  state: JobState;
  mode?: "preview" | "clean";
  runIdentifier?: string;
  error?: string;
  batchWindow?: string;
  period?: RunPeriod;
  resultsPerPage?: number;
  currentWindow?: string | null;
  oldestMail?: string | null;
  windowsScanned?: number;
  windowsSkipped?: number;
  entryCount?: number;
  duplicateGroups?: number;
  verificationCodes?: number;
  ruleMatches?: number;
  waitingToMove?: number;
  ignoredCount?: number;
  movedCount?: number;
  failedCount?: number;
  // Emails a move left alone because they, or the copy that stays, changed since the preview.
  skippedCount?: number;
  // Whether Clean would act on this preview's results instead of scanning again.
  previewReusable?: boolean;
  log?: string[];
  logLineCount?: number;
  progress?: {
    phase: "" | "connecting" | "scanning" | "matching" | "moving";
    account: string;
    folder: string;
    folderDone: number;
    folderTotal: number;
    windowMessages: number;
    totalMessages: number;
    lastSubject: string;
    lastSender: string;
    lastReceived: string;
    geminiRequests: number;
    moveDone: number;
    moveTotal: number;
  };
}

export interface ResultEntry {
  index: number;
  kind: "duplicate" | "verificationCode" | "rule";
  window: string;
  status: "found" | "ignored" | "moving" | "moved" | "partlyMoved" | "skipped" | "failed";
  details: PreviewGroup | PreviewCopy;
}

export interface ResultsPage {
  offset: number;
  total: number;
  entries: ResultEntry[];
}

export const busyStates: JobState[] = ["starting", "connecting", "running", "pausing", "moving"];

interface ServiceResponse {
  ok: boolean;
  running?: boolean;
  error?: string;
  status?: JobStatus;
  results?: ResultsPage;
}

async function serviceRequest(request: Record<string, unknown>, startIfNeeded: boolean): Promise<ServiceResponse> {
  const response = isTauri
    ? await invoke<ServiceResponse>("service_request", { request, startIfNeeded })
    : previewService(request);
  if (!response.ok) {
    throw new Error(response.error ?? "The background service refused the request");
  }
  return response;
}

// The service keeps running after the app closes; these reconnect to whatever it is doing.
export async function fetchJobStatus(): Promise<JobStatus> {
  const response = await serviceRequest({ command: "status" }, false);
  return response.running === false || !response.status ? { state: "idle" } : response.status;
}

export async function fetchResults(offset: number, limit: number): Promise<ResultsPage> {
  const response = await serviceRequest({ command: "results", offset, limit }, false);
  return response.results ?? { offset, total: 0, entries: [] };
}

export type RunPeriod = "all" | "month" | "week" | "day";

// period limits the run to mail from the last month, week or day; "all" goes back to the oldest mail.
export async function startJob(mode: "preview" | "clean", period: RunPeriod = "all"): Promise<void> {
  await serviceRequest({ command: "start", mode, period }, true);
}

export async function pauseJob(): Promise<void> {
  await serviceRequest({ command: "pause" }, false);
}

export async function moveFoundResults(): Promise<void> {
  await serviceRequest({ command: "move" }, true);
}

// Ignored matches are left out of Move and are never treated as matches again.
export async function setMatchIgnored(index: number, ignored: boolean): Promise<void> {
  await serviceRequest({ command: "ignore", index, ignored }, false);
}

export async function startOver(): Promise<void> {
  await serviceRequest({ command: "startOver" }, true);
}

export interface RuleTestResult {
  weeks: number;
  scanned: number;
  matched: number;
  examples: { account: string; folder: string; sender: string; subject: string; received: string }[];
}

// Counts how many emails from the last few weeks a saved rule would act on, changing nothing.
export async function testRule(ruleName: string, streamIdentifier: string): Promise<RuleTestResult> {
  const result = await runEngine(["test-rule", "--rule", ruleName], undefined, streamIdentifier);
  if (result.exit_code !== 0) {
    throw new Error(result.standard_error.replace(/^Error: /, "").trim() || "The test failed");
  }
  return parseJsonOutput<RuleTestResult>(result, { weeks: 4, scanned: 0, matched: 0, examples: [] });
}

// The folders of the master account (or another), for choosing where duplicates go.
export async function fetchFolders(accountName?: string): Promise<{ path: string; specialUse: string }[]> {
  const result = await runEngine(accountName ? ["list-folders", "--account", accountName] : ["list-folders"]);
  if (result.exit_code !== 0) {
    throw new Error(result.standard_error.replace(/^Error: /, "").trim() || "Could not list the folders");
  }
  return parseJsonOutput(result, []);
}

export interface MovedEmail {
  recordIdentifier: string;
  runIdentifier: string;
  movedAt: string;
  reason: string;
  subject: string;
  sender: string;
  received: string;
  sourceAccount: string;
  sourceFolder: string;
}

// Emails in the Duplicates folder that can be moved back, newest first.
export async function fetchMovedEmails(): Promise<MovedEmail[]> {
  return parseJsonOutput(await runEngine(["list-moves"]), []);
}

// Moves the chosen emails back where they came from, reporting progress lines on the stream.
export async function moveBack(recordIdentifiers: string[], streamIdentifier: string): Promise<EngineResult> {
  return runEngine(["restore", "--selected"], recordIdentifiers.join("\n"), streamIdentifier);
}

export interface SecretStatus {
  gemini: boolean;
  // How many saved passwords and sign-ins were just moved out of the macOS Keychain (once).
  movedFromKeychain?: number;
  googleClientSecret?: boolean;
  googleSignInAvailable?: boolean;
  accounts: Record<string, boolean>;
}

export interface ConnectionResult {
  ok: boolean;
  address?: string;
  folderCount?: number;
  error?: string;
}

const isTauri = typeof window !== "undefined" && "__TAURI_INTERNALS__" in window;

export async function readSettingsText(): Promise<string | null> {
  if (!isTauri) {
    return localStorage.getItem("email-cleaner-preview-settings");
  }
  return invoke<string | null>("read_settings");
}

export async function writeSettingsText(text: string): Promise<void> {
  if (!isTauri) {
    localStorage.setItem("email-cleaner-preview-settings", text);
    return;
  }
  await invoke("write_settings", { text });
}

export async function settingsLocation(): Promise<string> {
  if (!isTauri) {
    return "~/.config/email-cleaner/settings.json";
  }
  return invoke<string>("settings_location");
}

export async function runEngine(engineArguments: string[], input?: string, streamIdentifier?: string): Promise<EngineResult> {
  if (!isTauri) {
    return previewEngine(engineArguments, streamIdentifier);
  }
  return invoke<EngineResult>("run_engine", { arguments: engineArguments, input: input ?? null, streamIdentifier: streamIdentifier ?? null });
}

export function listenToEngine(handler: (line: EngineLine) => void): Promise<UnlistenFn> {
  if (!isTauri) {
    previewListeners.add(handler);
    return Promise.resolve(() => previewListeners.delete(handler));
  }
  return listen<EngineLine>("engine-line", (event) => handler(event.payload));
}

export async function openExternal(url: string): Promise<void> {
  if (!isTauri) {
    window.open(url, "_blank");
    return;
  }
  const { openUrl } = await import("@tauri-apps/plugin-opener");
  await openUrl(url);
}

function parseJsonOutput<T>(result: EngineResult, fallback: T): T {
  const lastLine = result.standard_output.trim().split("\n").pop() ?? "";
  try {
    return JSON.parse(lastLine) as T;
  } catch {
    return fallback;
  }
}

export async function checkSettings(): Promise<string | null> {
  const result = await runEngine(["check-settings"]);
  return result.exit_code === 0 ? null : result.standard_error.replace(/^Error: /, "").trim();
}

export async function fetchSecretStatus(): Promise<SecretStatus> {
  return parseJsonOutput(await runEngine(["secret-status"]), { gemini: false, accounts: {} });
}

export async function fetchRuns(): Promise<RunSummary[]> {
  return parseJsonOutput(await runEngine(["list-runs"]), []);
}

export async function saveAccountSecret(accountName: string, secret: string): Promise<void> {
  const result = await runEngine(["set-secret", "--account", accountName], secret);
  if (result.exit_code !== 0) {
    throw new Error(result.standard_error.replace(/^Error: /, "").trim());
  }
}

export async function saveGeminiKey(key: string): Promise<void> {
  const result = await runEngine(["set-secret", "--gemini"], key);
  if (result.exit_code !== 0) {
    throw new Error(result.standard_error.replace(/^Error: /, "").trim());
  }
}

export async function saveGoogleClientSecret(secret: string): Promise<void> {
  const result = await runEngine(["set-secret", "--google-client-secret"], secret);
  if (result.exit_code !== 0) {
    throw new Error(result.standard_error.replace(/^Error: /, "").trim());
  }
}

// Finds what would be moved without moving anything; the engine saves the list for moving later.
export async function runPreview(streamIdentifier: string): Promise<PreviewResult> {
  const result = await runEngine(["preview"], undefined, streamIdentifier);
  if (result.exit_code !== 0) {
    throw new Error(result.standard_error.replace(/^Error: /, "").trim() || "The preview failed");
  }
  return parseJsonOutput<PreviewResult>(result, { duplicateGroups: [], duplicateCount: 0, verificationCodes: [], moveCount: 0 });
}

export async function testConnection(accountName: string, streamIdentifier: string): Promise<ConnectionResult> {
  const result = await runEngine(["test-connection", "--account", accountName], undefined, streamIdentifier);
  return parseJsonOutput(result, { ok: false, error: result.standard_error.trim() || "No answer from the engine" });
}

// Microsoft's device sign-in prints a line such as "To sign in, use a web browser to open the
// page https://microsoft.com/devicelogin and enter the code ABCD1234 to authenticate."
export interface BrowserSignIn {
  provider: "Microsoft" | "Google";
  url: string;
  // Microsoft's device sign-in shows a code to type; Google's sign-in opens the page directly.
  code?: string;
}

export function findDeviceSignIn(line: string): BrowserSignIn | null {
  const google = line.match(/sign in with Google, open this page in your browser: (https:\/\/\S+)/);
  if (google) return { provider: "Google", url: google[1] };
  const match = line.match(/(https:\/\/\S+?)\s.*?code\s+([A-Z0-9-]{6,})/i);
  return match ? { provider: "Microsoft", url: match[1], code: match[2] } : null;
}

// ----- Browser preview stand-in -----

// A pretend background run: a few results arrive every second, window by window.
const previewJob = { mode: "preview" as "preview" | "clean", period: "all" as RunPeriod, startedAt: 0, paused: false, moved: false, ignored: new Set<number>() };

// Made-up emails for the stand-in's duplicate groups.
const duplicateSamples = [
  { sender: "newsletter@bakery.example", subject: "This week at the bakery", lines: ["Hi Alex,", "Fresh sourdough is back on Saturday mornings.", "See you soon!"] },
  { sender: "jordan@mail.example", subject: "Dinner on Friday?", lines: ["Hi Alex,", "Are we still on for dinner on Friday at 7?", "Jordan"] },
  { sender: "statements@bank.example", subject: "Your statement is ready", lines: ["Your November statement is ready to view.", "Sign in to your account to see it."] },
  { sender: "orders@shop.example", subject: "Your order has shipped", lines: ["Your order has shipped!", "Track your package: Order 1123-4471", "Arriving Thursday"] },
];

function duplicateSample(index: number): PreviewGroup {
  const sample = duplicateSamples[index % duplicateSamples.length];
  const inOneAccount = index % 5 === 4;
  return {
    accounts: inOneAccount ? ["alex@outlook.example"] : ["alex@outlook.example", "alex@gmail.example"],
    bodyLines: sample.lines,
    copies: [
      { account: "alex-outlook", accountAddress: "alex@outlook.example", sender: sample.sender, subject: sample.subject, folder: "Inbox", received: "2026-11-20T14:02:00Z", kept: true },
      inOneAccount
        ? { account: "alex-outlook", accountAddress: "alex@outlook.example", sender: sample.sender, subject: sample.subject, folder: "Archive", received: "2026-11-20T14:02:00Z", kept: false, matchPercent: 100 }
        : { account: "alex-gmail", accountAddress: "alex@gmail.example", sender: sample.sender, subject: sample.subject, folder: "INBOX", received: "2026-11-20T14:03:00Z", kept: false, matchPercent: index % 3 === 0 ? 100 : 94 - (index % 4) },
    ],
  };
}

function previewEntries(count: number): ResultEntry[] {
  const entries: ResultEntry[] = [];
  for (let index = 0; index < count; index++) {
    const week = Math.floor(index / 4);
    const window = `${30 - (week % 4) * 7}-Nov-2026 to ${6 + 30 - (week % 4) * 7}-Nov-2026`;
    const status = previewJob.ignored.has(index) ? "ignored" : previewJob.mode === "clean" || previewJob.moved ? "moved" : "found";
    if (index % 11 === 10) {
      entries.push({
        index,
        kind: "rule",
        window,
        status,
        details: { account: "alex-gmail", accountAddress: "alex@gmail.example", sender: "deals@store.example", subject: "Flash sale ends tonight", folder: "INBOX", received: "2026-11-21T08:00:00Z", kept: false, ruleName: "Store promotions", action: "archive" },
      });
      continue;
    }
    entries.push(
      index % 7 === 6
        ? {
            index,
            kind: "verificationCode",
            window,
            status,
            details: { account: "alex-gmail", accountAddress: "alex@gmail.example", sender: "no-reply@accounts.example", subject: `Your verification code is ${400000 + index}`, folder: "INBOX", received: "2026-11-02T08:00:00Z", kept: false },
          }
        : {
            index,
            kind: "duplicate",
            window,
            status,
            details: duplicateSample(index),
          },
    );
  }
  return entries;
}

function previewService(request: Record<string, unknown>): ServiceResponse {
  const elapsed = previewJob.startedAt ? (Date.now() - previewJob.startedAt) / 1000 : 0;
  const windowsScanned = Math.min(12, Math.floor(elapsed));
  const finished = previewJob.startedAt !== 0 && (windowsScanned >= 12 || previewJob.paused);
  const total = windowsScanned * 4;
  switch (request.command) {
    case "start":
      if (request.mode === "clean" && previewJob.mode === "preview" && finished) {
        previewJob.mode = "clean";
        previewJob.moved = true;
        return { ok: true };
      }
      previewJob.mode = request.mode as "preview" | "clean";
      previewJob.period = (request.period as RunPeriod) ?? "all";
      previewJob.startedAt = Date.now();
      previewJob.paused = false;
      previewJob.moved = false;
      return { ok: true };
    case "pause":
      previewJob.paused = true;
      return { ok: true };
    case "move":
      previewJob.moved = true;
      previewJob.mode = "clean";
      return { ok: true };
    case "startOver":
      return { ok: true };
    case "ignore":
      if (request.ignored) previewJob.ignored.add(Number(request.index));
      else previewJob.ignored.delete(Number(request.index));
      return { ok: true };
    case "results": {
      const offset = Number(request.offset ?? 0);
      const limit = Number(request.limit ?? 20);
      return { ok: true, results: { offset, total, entries: previewEntries(total).slice(offset, offset + limit) } };
    }
    default: {
      if (!previewJob.startedAt) return { ok: true, status: { state: "idle" } };
      const codes = previewEntries(total).filter((entry) => entry.kind === "verificationCode").length;
      const moved = previewJob.mode === "clean" || previewJob.moved ? total : 0;
      return {
        ok: true,
        status: {
          state: previewJob.paused ? "paused" : finished ? "finished" : "running",
          mode: previewJob.mode,
          batchWindow: "week",
          period: previewJob.period,
          resultsPerPage: 20,
          currentWindow: finished ? null : "23-Nov-2026 to 29-Nov-2026",
          windowsScanned,
          windowsSkipped: 0,
          entryCount: total,
          duplicateGroups: total - codes,
          verificationCodes: codes,
          waitingToMove: total - moved,
          movedCount: moved,
          failedCount: 0,
          previewReusable: previewJob.mode === "preview" && finished,
          progress: {
            phase: finished ? "" : "scanning",
            account: "alex@gmail.example",
            folder: "INBOX",
            folderDone: Math.floor((elapsed * 37) % 300),
            folderTotal: 300,
            windowMessages: Math.floor((elapsed * 37) % 300),
            totalMessages: Math.floor(elapsed * 37),
            lastSubject: "Your weekly roundup of deals",
            lastSender: "news@shop.example",
            lastReceived: "2026-11-25T14:02:00Z",
            geminiRequests: windowsScanned * 2,
            moveDone: 0,
            moveTotal: 0,
          },
          log: [
            'Connected to "alex-gmail" (alex@gmail.example at imap.gmail.com)',
            ...Array.from({ length: Math.floor(elapsed * 3.7) }, (_, line) => `alex@gmail.example › INBOX: ${(line + 1) * 10} of 300 · "Your weekly roundup of deals" from news@shop.example · 2026-11-25T14:02:00Z`),
          ],
        },
      };
    }
  }
}

const previewListeners = new Set<(line: EngineLine) => void>();

function previewEmit(streamIdentifier: string | undefined, line: string) {
  if (!streamIdentifier) return;
  for (const listener of previewListeners) {
    listener({ stream_identifier: streamIdentifier, line, is_error: false });
  }
}

const delay = (milliseconds: number) => new Promise((resolve) => setTimeout(resolve, milliseconds));

async function previewEngine(engineArguments: string[], streamIdentifier?: string): Promise<EngineResult> {
  const ok = (standard_output: string): EngineResult => ({ exit_code: 0, standard_output, standard_error: "" });
  switch (engineArguments[0]) {
    case "secret-status":
      return ok(JSON.stringify({ gemini: true, googleSignInAvailable: true, accounts: { "alex-outlook": true, "alex-gmail": true, "alex-company": false } }) + "\n");
    case "list-runs":
      return ok(
        JSON.stringify([
          { runIdentifier: "2026-12-09T18:02:11Z", movedCount: 214, restoredCount: 0 },
          { runIdentifier: "2026-12-02T08:45:30Z", movedCount: 37, restoredCount: 37 },
        ]) + "\n",
      );
    case "test-connection":
      await delay(600);
      previewEmit(streamIdentifier, "To sign in, use a web browser to open the page https://microsoft.com/devicelogin and enter the code F7KQ2MXRP to authenticate.");
      await delay(900);
      return ok(JSON.stringify({ ok: true, address: "alex@outlook.example at outlook.office365.com", folderCount: 23 }) + "\n");
    case undefined:
    case "clean": {
      const lines = [
        "Connected to \"alex-outlook\" (alex@outlook.example at outlook.office365.com)",
        "Connected to \"alex-company\" (alex@company.example at outlook.office365.com)",
        "Scanned 18234 messages in \"alex-outlook\"",
        "Scanned 6120 messages in \"alex-company\"",
        "Moved  alex-company | Inbox | 2026-11-02T14:11:09Z | news@shop.example | Your weekly deals | duplicate",
        "Moved  alex-outlook | Inbox | 2026-10-21T09:30:00Z | account-security@microsoft.com | Your security code | old verification code",
        "",
        "Moved 2 messages to \"Duplicates\" in \"alex-outlook\".",
        "Run identifier: 2026-12-10T20:30:00Z (undo with: email-cleaner restore --run 2026-12-10T20:30:00Z)",
      ];
      for (const line of lines) {
        await delay(250);
        previewEmit(streamIdentifier, line);
      }
      return ok(lines.join("\n"));
    }
    case "preview": {
      for (const line of ['Connected to "alex-gmail" (alex@gmail.example at imap.gmail.com)', 'Scanned 18234 messages in "alex-gmail"']) {
        await delay(300);
        previewEmit(streamIdentifier, line);
      }
      const preview: PreviewResult = {
        duplicateGroups: [
          {
            accounts: ["alex@gmail.example", "alex@company.example"],
            bodyLines: ["Hi Alex,", "See you Saturday!"],
            copies: [
              { account: "alex-gmail", accountAddress: "alex@gmail.example", sender: "jordan@mail.example", subject: "Test #1", folder: "INBOX", received: "2026-12-10T14:02:00Z", kept: true },
              { account: "alex-company", accountAddress: "alex@company.example", sender: "alex@company.example", subject: "Test #2", folder: "INBOX", received: "2026-12-10T14:03:00Z", kept: false },
            ],
          },
          {
            accounts: ["alex@gmail.example"],
            bodyLines: ["Your order has shipped!", "Track your package: Order 1123-4471", "Arriving Thursday, December 12"],
            copies: [
              { account: "alex-gmail", accountAddress: "alex@gmail.example", sender: "orders@shop.example", subject: "Your order has shipped", folder: "INBOX", received: "2026-12-08T09:10:00Z", kept: true },
              { account: "alex-gmail", accountAddress: "alex@gmail.example", sender: "orders@shop.example", subject: "Your order has shipped", folder: "Receipts", received: "2026-12-08T09:10:00Z", kept: false },
            ],
          },
        ],
        duplicateCount: 2,
        verificationCodes: [
          { account: "alex-gmail", accountAddress: "alex@gmail.example", sender: "no-reply@accounts.example", subject: "Your verification code is 482913", folder: "INBOX", received: "2026-11-02T08:00:00Z", kept: false },
        ],
        moveCount: 3,
      };
      return ok(JSON.stringify(preview) + "\n");
    }
    case "test-rule":
      await delay(800);
      previewEmit(streamIdentifier, "Checking alex@gmail.example…");
      await delay(800);
      return ok(JSON.stringify({ weeks: 4, scanned: 1284, matched: 37, examples: [
        { account: "alex@gmail.example", folder: "INBOX", sender: "news@shop.example", subject: "Your weekly deals", received: "2026-12-08T09:00:00Z" },
        { account: "alex@gmail.example", folder: "Offers", sender: "news@shop.example", subject: "Last chance: 30% off", received: "2026-12-01T09:00:00Z" },
      ] }) + "\n");
    case "list-folders":
      await delay(500);
      return ok(JSON.stringify([{ path: "INBOX", specialUse: "" }, { path: "Archive", specialUse: "\\Archive" }, { path: "Cleanup", specialUse: "" }, { path: "Cleanup/Duplicates", specialUse: "" }, { path: "Receipts", specialUse: "" }]) + "\n");
    case "list-moves": {
      const moved: MovedEmail[] = Array.from({ length: 57 }, (_, index) => ({
        recordIdentifier: `2026-12-11T18:00:00Z-${index + 1}`,
        runIdentifier: "2026-12-11T18:00:00Z",
        movedAt: "2026-12-11T18:05:00Z",
        reason: index % 9 === 8 ? "old verification code" : "duplicate",
        subject: index % 9 === 8 ? `Your verification code is ${300000 + index}` : `Weekly deals #${index + 1}`,
        sender: index % 9 === 8 ? "no-reply@accounts.example" : "news@shop.example",
        received: "2026-11-20T14:03:00Z",
        sourceAccount: index % 2 ? "alex@company.example" : "alex@gmail.example",
        sourceFolder: index % 3 ? "INBOX" : "Offers",
      }));
      return ok(JSON.stringify(moved) + "\n");
    }
    case "restore":
      await delay(400);
      previewEmit(streamIdentifier, "Restored 37 messages.");
      return ok("Restored 37 messages.\n");
    default:
      return ok("Saved.\n");
  }
}
