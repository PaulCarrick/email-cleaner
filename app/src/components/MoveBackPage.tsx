import { useEffect, useMemo, useState } from "react";
import { busyStates, fetchJobStatus, fetchMovedEmails, listenToEngine, moveBack, type MovedEmail } from "../engine";
import { Icon, StatusPill } from "./ui";

const pageSize = 50;
const streamIdentifier = "move-back";

function formatDate(isoTime: string): string {
  const date = new Date(isoTime);
  return Number.isNaN(date.getTime()) ? isoTime : date.toLocaleString(undefined, { dateStyle: "medium", timeStyle: "short" });
}

// Lists the emails in the Duplicates folder and moves the chosen ones back where they came from.
export function MoveBackPage() {
  const [moved, setMoved] = useState<MovedEmail[] | null>(null);
  const [selected, setSelected] = useState<Set<string>>(new Set());
  const [search, setSearch] = useState("");
  const [page, setPage] = useState(0);
  const [running, setRunning] = useState(false);
  const [runBusy, setRunBusy] = useState(false);
  const [lines, setLines] = useState<string[]>([]);
  const [summary, setSummary] = useState<string | null>(null);

  const load = async () => {
    setMoved(await fetchMovedEmails().catch(() => []));
    setRunBusy(busyStates.includes((await fetchJobStatus().catch(() => ({ state: "idle" as const }))).state));
  };

  useEffect(() => {
    load();
    const unlisten = listenToEngine((line) => {
      if (line.stream_identifier === streamIdentifier) setLines((current) => [...current.slice(-300), line.line]);
    });
    return () => {
      unlisten.then((stop) => stop());
    };
  }, []);

  const filtered = useMemo(() => {
    const words = search.toLowerCase().split(/\s+/).filter(Boolean);
    return (moved ?? []).filter((email) => {
      const text = `${email.subject} ${email.sender} ${email.sourceAccount} ${email.sourceFolder} ${email.reason}`.toLowerCase();
      return words.every((word) => text.includes(word));
    });
  }, [moved, search]);

  const pageCount = Math.max(1, Math.ceil(filtered.length / pageSize));
  const shown = filtered.slice(page * pageSize, (page + 1) * pageSize);
  const allFilteredSelected = filtered.length > 0 && filtered.every((email) => selected.has(email.recordIdentifier));

  const toggle = (recordIdentifier: string) => {
    const next = new Set(selected);
    if (next.has(recordIdentifier)) next.delete(recordIdentifier);
    else next.add(recordIdentifier);
    setSelected(next);
  };

  const toggleAll = () => {
    const next = new Set(selected);
    for (const email of filtered) {
      if (allFilteredSelected) next.delete(email.recordIdentifier);
      else next.add(email.recordIdentifier);
    }
    setSelected(next);
  };

  const start = async () => {
    const chosen = [...selected];
    if (!window.confirm(`Move ${chosen.length} ${chosen.length === 1 ? "email" : "emails"} back where they came from?`)) return;
    setRunning(true);
    setLines([]);
    setSummary(null);
    const result = await moveBack(chosen, streamIdentifier).catch((error) => ({
      exit_code: 1,
      standard_output: "",
      standard_error: String(error),
    }));
    const lastLine = result.standard_output.trim().split("\n").pop() ?? "";
    setSummary(result.exit_code === 0 || lastLine.startsWith("Restored") ? lastLine : result.standard_error.trim() || lastLine);
    setSelected(new Set());
    setRunning(false);
    load();
  };

  return (
    <div className="page">
      <header className="page-header">
        <div>
          <h1>Move back</h1>
          <p>
            Emails Email Cleaner moved into Duplicates. Pick any to put them back in the account and folder they came from.
            Copies from other accounts are taken out of Duplicates and the originals come back from Deleted Items.
          </p>
        </div>
      </header>

      {runBusy && <div className="notice">A Preview or Clean is running. Pause it before moving emails back.</div>}
      {summary && <div className="notice">{summary}</div>}

      <section className="card move-back">
        <div className="move-back-toolbar">
          <label className="select-all">
            <input type="checkbox" checked={allFilteredSelected} onChange={toggleAll} disabled={filtered.length === 0 || running} />
            <span>
              Select all{search ? " shown" : ""} ({filtered.length})
            </span>
          </label>
          <input
            className="input search"
            placeholder="Search subject, sender, account or folder"
            value={search}
            onChange={(event) => {
              setSearch(event.target.value);
              setPage(0);
            }}
          />
          <button type="button" className="button primary" disabled={selected.size === 0 || running || runBusy} onClick={start}>
            {running ? <span className="spinner light" /> : <Icon name="undo" />}
            Move back {selected.size > 0 ? selected.size : ""} {selected.size === 1 ? "email" : "emails"}
          </button>
        </div>

        {moved === null ? (
          <p className="muted">Loading…</p>
        ) : moved.length === 0 ? (
          <p className="card-description">Nothing has been moved yet.</p>
        ) : (
          <>
            <ul className="moved-list">
              {shown.map((email) => (
                <li key={email.recordIdentifier} className={selected.has(email.recordIdentifier) ? "moved-item selected" : "moved-item"}>
                  <label>
                    <input
                      type="checkbox"
                      checked={selected.has(email.recordIdentifier)}
                      onChange={() => toggle(email.recordIdentifier)}
                      disabled={running}
                    />
                    <span className="moved-text">
                      <span className="moved-subject">{email.subject || "(no subject)"}</span>
                      <span className="muted">
                        {email.sender || "unknown sender"}
                        {email.received && ` · ${formatDate(email.received)}`}
                      </span>
                      {email.reason.startsWith("rule") && <span className="muted">{email.reason.replace(/^rule /, "Rule ")}</span>}
                      <span className="muted">
                        Back to {email.sourceAccount} › {email.sourceFolder} · moved {formatDate(email.movedAt)}
                      </span>
                    </span>
                    <StatusPill tone={email.reason === "duplicate" ? "accent" : email.reason.startsWith("rule") ? "warning" : "neutral"}>
                      {email.reason === "duplicate" ? "Duplicate" : email.reason.startsWith("rule") ? "Rule" : "Old code"}
                    </StatusPill>
                  </label>
                </li>
              ))}
            </ul>
            {pageCount > 1 && (
              <div className="pager">
                <button type="button" className="button secondary" disabled={page === 0} onClick={() => setPage(page - 1)}>
                  Previous
                </button>
                <span className="muted">
                  Page {page + 1} of {pageCount}
                </span>
                <button type="button" className="button secondary" disabled={page + 1 >= pageCount} onClick={() => setPage(page + 1)}>
                  Next
                </button>
              </div>
            )}
          </>
        )}
      </section>

      {(running || lines.length > 0) && (
        <section className="card">
          <h2 className="card-title">Activity {running && <StatusPill tone="accent">Moving back</StatusPill>}</h2>
          <div className="log">
            {lines.map((line, index) => (
              <div key={index} className={line.startsWith("SKIPPED") ? "log-line failed" : "log-line"}>
                {line}
              </div>
            ))}
          </div>
        </section>
      )}
    </div>
  );
}
