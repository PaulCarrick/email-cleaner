import { useEffect, useRef, useState } from "react";
import type { Settings } from "../settings";
import {
  fetchRuns,
  findDeviceSignIn,
  listenToEngine,
  runEngine,
  runPreview,
  type BrowserSignIn,
  type PreviewResult,
  type RunSummary,
} from "../engine";
import { PreviewResults } from "./PreviewResults";
import { SignInCard } from "./SignInCard";
import { Icon, StatusPill } from "./ui";

interface LogLine {
  text: string;
  tone: "moved" | "failed" | "info" | "error" | "summary";
}

function classifyLine(text: string, isError: boolean): LogLine {
  if (isError || text.startsWith("FAILED") || text.startsWith("SKIPPED")) return { text, tone: isError ? "error" : "failed" };
  if (text.startsWith("Moved  ") || text.startsWith("Restored ")) return { text, tone: "moved" };
  if (text.startsWith("Moved ") || text.startsWith("Run identifier") || text.startsWith("Nothing")) return { text, tone: "summary" };
  return { text, tone: "info" };
}

function formatRunTime(runIdentifier: string): string {
  const date = new Date(runIdentifier);
  if (Number.isNaN(date.getTime())) return runIdentifier;
  return date.toLocaleString(undefined, { dateStyle: "medium", timeStyle: "short" });
}

export function CleanPage(props: { settings: Settings; hasUnsavedChanges: boolean; hasProblems: boolean }) {
  const { settings } = props;
  const [running, setRunning] = useState<null | "clean" | string>(null);
  const [lines, setLines] = useState<LogLine[]>([]);
  const [deviceSignIn, setDeviceSignIn] = useState<BrowserSignIn | null>(null);
  const [runs, setRuns] = useState<RunSummary[]>([]);
  const [exitCode, setExitCode] = useState<number | null>(null);
  const [preview, setPreview] = useState<PreviewResult | null>(null);
  const logEnd = useRef<HTMLDivElement>(null);
  const streamIdentifier = "clean";

  const refreshRuns = () => fetchRuns().then(setRuns).catch(() => setRuns([]));

  useEffect(() => {
    refreshRuns();
    const unlisten = listenToEngine((line) => {
      if (line.stream_identifier !== streamIdentifier) return;
      const signIn = findDeviceSignIn(line.line);
      if (signIn) {
        setDeviceSignIn(signIn);
      } else if (line.line.startsWith("Connected to")) {
        setDeviceSignIn(null);
      }
      // The preview's result arrives as one JSON line, shown as cards instead of in the log.
      if (line.line.startsWith("{")) return;
      setLines((current) => [...current, classifyLine(line.line, line.is_error)]);
    });
    return () => {
      unlisten.then((stop) => stop());
    };
  }, []);

  useEffect(() => {
    logEnd.current?.scrollIntoView({ block: "end" });
  }, [lines]);

  const startEngine = async (engineArguments: string[], label: string) => {
    setRunning(label);
    setLines([]);
    setExitCode(null);
    setDeviceSignIn(null);
    try {
      const result = await runEngine(engineArguments, undefined, streamIdentifier);
      setExitCode(result.exit_code);
    } catch (error) {
      setLines((current) => [...current, { text: String(error), tone: "error" }]);
      setExitCode(1);
    }
    setDeviceSignIn(null);
    setRunning(null);
    refreshRuns();
  };

  const startPreview = async () => {
    setRunning("preview");
    setLines([]);
    setExitCode(null);
    setPreview(null);
    setDeviceSignIn(null);
    try {
      setPreview(await runPreview(streamIdentifier));
      setExitCode(0);
    } catch (error) {
      setLines((current) => [...current, { text: String(error instanceof Error ? error.message : error), tone: "error" }]);
      setExitCode(1);
    }
    setDeviceSignIn(null);
    setRunning(null);
  };

  const moveFromPreview = async () => {
    await startEngine(["clean", "--from-preview"], "move");
    setPreview(null);
  };

  const master = settings.accounts.find((account) => account.name === settings.masterAccount);
  const blocked = props.hasUnsavedChanges || props.hasProblems || settings.accounts.length === 0;

  return (
    <div className="page">
      <header className="page-header">
        <div>
          <h1>Clean</h1>
          <p>Scan every account and move duplicates and old verification codes. You can undo any run.</p>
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
            <strong>{master?.emailAddress || "the master account"}</strong>. Verification codes older than{" "}
            <strong>{settings.verificationCodeMaximumAgeDays} days</strong> are included.
            {settings.gemini.enabled ? " Smart matching is on." : " Smart matching is off."}
          </div>
        </div>
        <div className="hero-action">
          <div className="hero-buttons">
            <button type="button" className="button secondary large" disabled={blocked || running !== null} onClick={startPreview}>
              {running === "preview" ? <span className="spinner" /> : <Icon name="rules" />}
              {running === "preview" ? "Looking…" : "Preview"}
            </button>
            <button type="button" className="button primary large" disabled={blocked || running !== null} onClick={() => startEngine(["clean"], "clean")}>
              {running === "clean" ? <span className="spinner light" /> : <Icon name="play" />}
              {running === "clean" ? "Cleaning…" : "Clean mailboxes"}
            </button>
          </div>
          {props.hasUnsavedChanges && <span className="field-hint">Save your changes first.</span>}
          {!props.hasUnsavedChanges && props.hasProblems && <span className="field-hint">Fix the settings problems first.</span>}
        </div>
      </section>

      {deviceSignIn && <SignInCard signIn={deviceSignIn} waitingText="Cleaning continues once you have signed in." />}

      {preview && (
        <PreviewResults
          preview={preview}
          moving={running === "move"}
          disabled={running !== null || props.hasUnsavedChanges}
          onMove={moveFromPreview}
          onDiscard={() => setPreview(null)}
        />
      )}

      {(lines.length > 0 || running) && (
        <section className="card log-card">
          <div className="log-header">
            <h2 className="card-title">Activity</h2>
            {running && <StatusPill tone="accent">Running</StatusPill>}
            {!running && exitCode === 0 && <StatusPill tone="success">Finished</StatusPill>}
            {!running && exitCode !== null && exitCode !== 0 && <StatusPill tone="warning">Finished with problems</StatusPill>}
          </div>
          <div className="log">
            {lines.map((line, index) => (
              <div key={index} className={`log-line ${line.tone}`}>
                {line.text || " "}
              </div>
            ))}
            <div ref={logEnd} />
          </div>
        </section>
      )}

      <section className="card">
        <h2 className="card-title">History</h2>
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
                    <button
                      type="button"
                      className="button secondary"
                      disabled={running !== null || props.hasUnsavedChanges}
                      onClick={() => startEngine(["restore", "--run", run.runIdentifier], run.runIdentifier)}
                    >
                      {running === run.runIdentifier ? <span className="spinner" /> : <Icon name="undo" />}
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
