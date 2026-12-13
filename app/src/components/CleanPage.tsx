import { useCallback, useEffect, useRef, useState } from "react";
import type { Settings } from "../settings";
import {
  busyStates,
  fetchJobStatus,
  fetchResults,
  fetchRuns,
  findDeviceSignIn,
  moveFoundResults,
  pauseJob,
  setMatchIgnored,
  runEngine,
  startJob,
  startOver,
  type BrowserSignIn,
  type JobStatus,
  type ResultEntry,
  type RunPeriod,
  type RunSummary,
} from "../engine";
import { BatchResults } from "./BatchResults";
import { SignInCard } from "./SignInCard";
import { Icon, StatusPill } from "./ui";

const pollMilliseconds = 1000;

function formatRunTime(runIdentifier: string): string {
  const date = new Date(runIdentifier);
  if (Number.isNaN(date.getTime())) return runIdentifier;
  return date.toLocaleString(undefined, { dateStyle: "medium", timeStyle: "short" });
}

function describeState(status: JobStatus): { text: string; tone: "success" | "neutral" | "warning" | "danger" | "accent" } {
  switch (status.state) {
    case "starting":
    case "connecting":
      return { text: "Connecting", tone: "accent" };
    case "running":
      return { text: status.mode === "clean" ? "Cleaning" : "Previewing", tone: "accent" };
    case "pausing":
      return { text: "Pausing after this window", tone: "warning" };
    case "paused":
      return { text: "Paused", tone: "warning" };
    case "moving":
      return { text: "Moving", tone: "accent" };
    case "finished":
      return { text: "Finished", tone: "success" };
    case "failed":
      return { text: "Stopped by an error", tone: "danger" };
    default:
      return { text: "Idle", tone: "neutral" };
  }
}

export function CleanPage(props: { settings: Settings; hasUnsavedChanges: boolean; hasProblems: boolean }) {
  const { settings } = props;
  const [status, setStatus] = useState<JobStatus>({ state: "idle" });
  const [entries, setEntries] = useState<ResultEntry[]>([]);
  const [total, setTotal] = useState(0);
  const [page, setPage] = useState(0);
  const [requestError, setRequestError] = useState<string | null>(null);
  const [runs, setRuns] = useState<RunSummary[]>([]);
  const [undoing, setUndoing] = useState<string | null>(null);
  const [undoMessage, setUndoMessage] = useState<string | null>(null);
  const [showLog, setShowLog] = useState(false);
  // Which mail a run covers, remembered between visits.
  const [period, setPeriod] = useState<RunPeriod>(() => (localStorage.getItem("email-cleaner-period") as RunPeriod) || "all");
  const choosePeriod = (value: RunPeriod) => {
    setPeriod(value);
    localStorage.setItem("email-cleaner-period", value);
  };
  const logBox = useRef<HTMLDivElement>(null);
  const pageRef = useRef(page);
  pageRef.current = page;

  const pageSize = status.resultsPerPage ?? settings.resultsPerPage;
  const busy = busyStates.includes(status.state);
  const blocked = props.hasUnsavedChanges || props.hasProblems || settings.accounts.length === 0;
  // Right after a preview of the same mail, Clean moves what it found instead of scanning again.
  const cleanUsesPreview = !busy && status.mode === "preview" && status.previewReusable === true && (status.period ?? "all") === period;

  const refresh = useCallback(async () => {
    try {
      const latest = await fetchJobStatus();
      setStatus(latest);
      const results = await fetchResults(pageRef.current * (latest.resultsPerPage ?? settings.resultsPerPage), latest.resultsPerPage ?? settings.resultsPerPage);
      setEntries(results.entries);
      setTotal(results.total);
      setRequestError(null);
    } catch (error) {
      setRequestError(error instanceof Error ? error.message : String(error));
    }
  }, [settings.resultsPerPage]);

  const refreshRuns = () => fetchRuns().then(setRuns).catch(() => setRuns([]));

  // Reconnect to a run that is already going, and keep updating while one is.
  useEffect(() => {
    refresh();
    refreshRuns();
  }, [refresh]);
  useEffect(() => {
    if (!busy) return;
    const timer = setInterval(refresh, pollMilliseconds);
    return () => clearInterval(timer);
  }, [busy, refresh]);
  useEffect(() => {
    if (!busy) refreshRuns();
  }, [busy]);
  useEffect(() => {
    refresh();
  }, [page, refresh]);

  // Keep the newest activity in view inside the log, without scrolling the page.
  useEffect(() => {
    const box = logBox.current;
    if (box) box.scrollTop = box.scrollHeight;
  }, [status.logLineCount, status.log?.length, showLog]);

  const act = async (action: () => Promise<void>) => {
    try {
      await action();
      setRequestError(null);
    } catch (error) {
      setRequestError(error instanceof Error ? error.message : String(error));
    }
    await refresh();
  };

  const begin = (mode: "preview" | "clean") =>
    act(async () => {
      setPage(0);
      await startJob(mode, period);
    });

  const undo = async (runIdentifier: string) => {
    setUndoing(runIdentifier);
    const result = await runEngine(["restore", "--run", runIdentifier]);
    const summary = result.standard_output.trim().split("\n").pop() ?? "";
    setUndoMessage(result.exit_code === 0 ? summary : result.standard_error.trim() || summary);
    setUndoing(null);
    refreshRuns();
  };

  const signIn: BrowserSignIn | null = busy
    ? (status.log ?? []).map(findDeviceSignIn).filter((found): found is BrowserSignIn => found !== null).pop() ?? null
    : null;
  const connectedAfterSignIn = signIn && (status.log ?? []).slice(-3).some((line) => line.startsWith("Connected to"));
  const master = settings.accounts.find((account) => account.name === settings.masterAccount);
  const stateLabel = describeState(status);
  const windowName = status.batchWindow ?? settings.batchWindow;
  // A run limited to today checks one day, whatever the batch size.
  const checkedUnit = status.period === "day" ? "day" : windowName;
  const checkedCount = status.windowsScanned ?? 0;
  // Once a clean, or the Move after a preview, has finished, the page shows that it's done
  // instead of the results.
  const cleaned =
    status.state === "finished" &&
    (status.mode === "clean" || ((status.movedCount ?? 0) > 0 && (status.waitingToMove ?? 0) === 0));
  const movedCount = status.movedCount ?? 0;

  return (
    <div className="page">
      <header className="page-header">
        <div>
          <h1>Clean</h1>
          <p>
            Works back from today one {windowName} at a time, skipping {windowName}s already cleaned. It keeps going in the
            background if you close the app, and you can undo any run.
          </p>
        </div>
      </header>

      <section className="card hero">
        <div className="hero-text">
          <div className="hero-stat">
            <span className="hero-number">{settings.accounts.length}</span>
            <span className="muted">{settings.accounts.length === 1 ? "account" : "accounts"}</span>
          </div>
          <div className="hero-detail">
            Moved mail goes to <strong>{settings.duplicatesFolderName}</strong> in{" "}
            <strong>{settings.duplicatesInMasterAccount ? master?.emailAddress || "the master account" : "each account"}</strong>. Verification codes older than{" "}
            <strong>{settings.verificationCodeMaximumAgeDays} days</strong> are included.
            {settings.gemini.enabled ? " Smart matching is on." : " Smart matching is off."}
          </div>
        </div>
        <div className="hero-action">
          <label className="period-field">
            <span className="field-label">Check mail from</span>
            <select className="input select" value={period} disabled={busy} onChange={(event) => choosePeriod(event.target.value as RunPeriod)}>
              <option value="all">All</option>
              <option value="month">The last month</option>
              <option value="week">The last 7 days</option>
              <option value="day">Today</option>
            </select>
          </label>
          <div className="hero-buttons">
            {busy ? (
              <button type="button" className="button secondary large" disabled={status.state === "pausing" || status.state === "moving"} onClick={() => act(pauseJob)}>
                <Icon name="pause" /> Pause
              </button>
            ) : (
              <>
                <button type="button" className="button secondary large" disabled={blocked} onClick={() => begin("preview")}>
                  <Icon name="rules" /> Preview
                </button>
                <button type="button" className="button primary large" disabled={blocked} onClick={() => begin("clean")}>
                  <Icon name="play" /> Clean mailboxes
                </button>
              </>
            )}
          </div>
          {cleanUsesPreview && !blocked && (
            <span className="field-hint">
              {status.state === "paused"
                ? "Clean moves what the preview found without checking it again, then cleans the rest."
                : "Clean moves what the preview found without checking your mail again."}
            </span>
          )}
          {props.hasUnsavedChanges && <span className="field-hint">Save your changes first.</span>}
          {!props.hasUnsavedChanges && props.hasProblems && <span className="field-hint">Fix the settings problems first.</span>}
        </div>
      </section>

      {signIn && !connectedAfterSignIn && <SignInCard signIn={signIn} waitingText="The run continues once you have signed in." />}
      {requestError && <div className="notice danger">{requestError}</div>}

      {cleaned && (
        <section className="card run-card">
          <div className="run-header">
            <h2 className="card-title">
              Cleaned <StatusPill tone="success">Finished</StatusPill>
            </h2>
          </div>
          <p className="card-description">
            {movedCount === 0
              ? "Nothing needed cleaning."
              : `${movedCount} ${movedCount === 1 ? "email was" : "emails were"} cleaned.`}{" "}
            {status.period && status.period !== "all"
              ? `Checked ${status.period === "day" ? "today's mail" : status.period === "week" ? "mail from the last 7 days" : "mail from the last month"}.`
              : "Checked all your mail."}{" "}
            {movedCount > 0 && "You can undo it under History."}
          </p>
          {(status.skippedCount ?? 0) > 0 && (
            <div className="notice">
              {status.skippedCount} {status.skippedCount === 1 ? "email was" : "emails were"} left alone because {status.skippedCount === 1 ? "it" : "they"}, or the copy that stays, changed on the server since the preview.
            </div>
          )}
          {(status.failedCount ?? 0) > 0 && (
            <div className="notice danger">
              {status.failedCount} {status.failedCount === 1 ? "email" : "emails"} could not be moved. Their {windowName}s will be checked again next time.
            </div>
          )}
        </section>
      )}

      {status.state !== "idle" && !cleaned && (
        <section className="card run-card">
          <div className="run-header">
            <h2 className="card-title">
              {status.mode === "clean" ? "Cleaning" : "Preview"} <StatusPill tone={stateLabel.tone}>{stateLabel.text}</StatusPill>
            </h2>
            {status.mode === "preview" && (status.waitingToMove ?? 0) > 0 && (
              <button type="button" className="button primary" disabled={blocked || status.state === "moving"} onClick={() => act(moveFoundResults)}>
                <Icon name="play" /> Move {status.waitingToMove} {status.waitingToMove === 1 ? "email" : "emails"} found{busy ? " so far" : ""}
              </button>
            )}
          </div>
          <div className="run-stats">
            <div>
              <span className="run-number">{checkedCount}</span>
              <span className="muted">
                {checkedUnit}
                {checkedCount === 1 ? "" : "s"} checked
              </span>
            </div>
            <div>
              <span className="run-number">{status.windowsSkipped ?? 0}</span>
              <span className="muted">already cleaned</span>
            </div>
            <div>
              <span className="run-number">{status.duplicateGroups ?? 0}</span>
              <span className="muted">duplicate groups</span>
            </div>
            <div>
              <span className="run-number">{status.verificationCodes ?? 0}</span>
              <span className="muted">old codes</span>
            </div>
            <div>
              <span className="run-number">{status.ruleMatches ?? 0}</span>
              <span className="muted">rule matches</span>
            </div>
            <div>
              <span className="run-number">{status.movedCount ?? 0}</span>
              <span className="muted">moved</span>
            </div>
            <div>
              <span className="run-number">{status.ignoredCount ?? 0}</span>
              <span className="muted">ignored</span>
            </div>
          </div>
          {status.period && status.period !== "all" && (
            <div className="muted">
              Limited to {status.period === "day" ? "today's mail" : status.period === "week" ? "mail from the last 7 days" : "mail from the last month"}.
            </div>
          )}
          {busy && status.progress && <ProgressPanel status={status} />}
          {status.state === "paused" && <div className="muted">Paused. The next run continues where this one stopped.</div>}
          {status.state === "failed" && <div className="notice danger">{status.error}</div>}
          {(status.skippedCount ?? 0) > 0 && (
            <div className="notice">
              {status.skippedCount} {status.skippedCount === 1 ? "email was" : "emails were"} left alone because {status.skippedCount === 1 ? "it" : "they"}, or the copy that stays, changed on the server since the preview.
            </div>
          )}
          {(status.failedCount ?? 0) > 0 && (
            <div className="notice danger">
              {status.failedCount} {status.failedCount === 1 ? "email" : "emails"} could not be moved. Their {windowName}s will be checked again next time.
            </div>
          )}
          <button type="button" className="link" onClick={() => setShowLog(!showLog)}>
            {showLog ? "Hide activity" : "Show activity"}
          </button>
          {showLog && (
            <div className="log" ref={logBox}>
              {(status.log ?? []).length === 0 && <div className="log-line">Starting…</div>}
              {(status.log ?? []).map((line, index) => (
                <div key={index} className={line.startsWith("FAILED") || line.startsWith("Error") ? "log-line failed" : "log-line"}>
                  {line}
                </div>
              ))}
            </div>
          )}
        </section>
      )}

      {!cleaned && (
        <BatchResults
          entries={entries}
          total={total}
          page={page}
          pageSize={pageSize}
          onPageChange={setPage}
          onIgnoreChange={(index, ignored) => act(() => setMatchIgnored(index, ignored))}
        />
      )}

      <section className="card">
        <div className="run-header">
          <h2 className="card-title">History</h2>
          <button
            type="button"
            className="link"
            disabled={busy}
            onClick={() => {
              if (window.confirm(`Forget which ${windowName}s were already cleaned? The next run checks everything again.`)) {
                act(startOver);
              }
            }}
          >
            Start over
          </button>
        </div>
        {undoMessage && <div className="notice">{undoMessage}</div>}
        {runs.length === 0 ? (
          <p className="card-description">No runs yet. Each run is listed here so you can put its messages back.</p>
        ) : (
          <ul className="history">
            {runs.map((run) => {
              const fullyRestored = run.restoredCount >= run.movedCount;
              return (
                <li key={run.runIdentifier} className="history-item">
                  <div>
                    <div className="history-title">{formatRunTime(run.runIdentifier)}</div>
                    <div className="muted">
                      {run.movedCount} moved
                      {run.restoredCount > 0 && ` · ${run.restoredCount} put back`}
                    </div>
                  </div>
                  {fullyRestored ? (
                    <StatusPill tone="neutral">Undone</StatusPill>
                  ) : (
                    <button type="button" className="button secondary" disabled={busy || undoing !== null || props.hasUnsavedChanges} onClick={() => undo(run.runIdentifier)}>
                      {undoing === run.runIdentifier ? <span className="spinner" /> : <Icon name="undo" />}
                      Undo
                    </button>
                  )}
                </li>
              );
            })}
          </ul>
        )}
      </section>
    </div>
  );
}

const phaseNames: Record<string, string> = {
  connecting: "Connecting to your accounts",
  scanning: "Reading emails",
  matching: "Comparing emails",
  moving: "Moving emails",
};

// Live details of what the run is doing, refreshed every second.
function ProgressPanel(props: { status: JobStatus }) {
  const progress = props.status.progress!;
  const received = progress.lastReceived ? new Date(progress.lastReceived) : null;
  return (
    <div className="progress-panel">
      <div className="progress-phase">
        <span className="spinner" />
        <strong>{phaseNames[progress.phase] ?? "Working"}</strong>
        {props.status.currentWindow && <span className="muted">· {props.status.currentWindow}</span>}
      </div>
      <dl className="progress-fields">
        {progress.account && (
          <>
            <dt>Account</dt>
            <dd>{progress.account}</dd>
          </>
        )}
        {progress.phase === "scanning" && progress.folder && (
          <>
            <dt>Folder</dt>
            <dd>
              {progress.folder}
              {progress.folderTotal > 0 && ` · ${progress.folderDone} of ${progress.folderTotal}`}
            </dd>
          </>
        )}
        {progress.phase === "moving" && (
          <>
            <dt>Moved</dt>
            <dd>
              {progress.moveDone} of {progress.moveTotal}
            </dd>
          </>
        )}
        <dt>Emails read</dt>
        <dd>
          {progress.windowMessages.toLocaleString()} in this {props.status.batchWindow ?? "period"} · {progress.totalMessages.toLocaleString()} in all
        </dd>
        {progress.lastSubject && (
          <>
            <dt>Last email</dt>
            <dd>
              "{progress.lastSubject}" from {progress.lastSender}
              {received && !Number.isNaN(received.getTime()) && ` · ${received.toLocaleString(undefined, { dateStyle: "medium", timeStyle: "short" })}`}
            </dd>
          </>
        )}
        <dt>Gemini requests</dt>
        <dd>{progress.geminiRequests}</dd>
      </dl>
    </div>
  );
}
