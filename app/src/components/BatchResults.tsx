import type { PreviewCopy, PreviewGroup, ResultEntry } from "../engine";
import { formatDate, GroupCard } from "./PreviewResults";
import { Icon, StatusPill } from "./ui";

const statusLabels: Record<ResultEntry["status"], { text: string; tone: "success" | "neutral" | "warning" | "danger" | "accent" }> = {
  found: { text: "Not moved yet", tone: "neutral" },
  ignored: { text: "Ignored", tone: "warning" },
  moving: { text: "Moving…", tone: "accent" },
  moved: { text: "Moved", tone: "success" },
  partlyMoved: { text: "Partly moved", tone: "warning" },
  skipped: { text: "Changed since the preview, left alone", tone: "neutral" },
  failed: { text: "Not moved", tone: "danger" },
};

function EntryHeader(props: { entry: ResultEntry }) {
  const label = statusLabels[props.entry.status];
  return (
    <div className="entry-header">
      <span className="muted">
        {props.entry.kind === "duplicate"
          ? "Duplicates"
          : props.entry.kind === "rule"
            ? `Rule: ${(props.entry.details as PreviewCopy).ruleName}`
            : "Old verification code"}{" "}
        · {props.entry.window}
      </span>
      <StatusPill tone={label.tone}>{label.text}</StatusPill>
    </div>
  );
}

const actionLabels: Record<string, string> = {
  move: "Move to",
  delete: "Delete (to Deleted Items)",
  archive: "Archive",
  junk: "Mark as junk",
};

function RuleCard(props: { match: PreviewCopy }) {
  const { match } = props;
  return (
    <article className="card preview-group">
      <div className="preview-row">
        <span className="preview-label">Account</span>
        <span className="preview-accounts">{match.accountAddress}</span>
      </div>
      <dl className="preview-fields wide">
        <dt>Sender</dt>
        <dd>{match.sender || "(none)"}</dd>
        <dt>Subject</dt>
        <dd>{match.subject || "(no subject)"}</dd>
        <dt>Action</dt>
        <dd>
          <strong>
            {actionLabels[match.action ?? "move"]}
            {match.action === "move" ? ` ${match.destinationFolder}` : ""}
          </strong>
        </dd>
      </dl>
      <div className="preview-copy-place">
        {match.folder} · {formatDate(match.received)}
      </div>
    </article>
  );
}

function CodeCard(props: { code: PreviewCopy }) {
  const { code } = props;
  return (
    <article className="card preview-group">
      <div className="preview-row">
        <span className="preview-label">Account</span>
        <span className="preview-accounts">{code.accountAddress}</span>
      </div>
      <dl className="preview-fields wide">
        <dt>Sender</dt>
        <dd>{code.sender || "(none)"}</dd>
        <dt>Subject</dt>
        <dd>{code.subject || "(no subject)"}</dd>
      </dl>
      <div className="preview-copy-place">
        {code.folder} · {formatDate(code.received)}
      </div>
    </article>
  );
}

// One page of results; pages fill in while the run continues.
export function BatchResults(props: {
  entries: ResultEntry[];
  total: number;
  page: number;
  pageSize: number;
  onPageChange: (page: number) => void;
  onIgnoreChange: (index: number, ignored: boolean) => void;
}) {
  const pageCount = Math.max(1, Math.ceil(props.total / props.pageSize));
  const firstShown = props.total === 0 ? 0 : props.page * props.pageSize + 1;
  const lastShown = Math.min(props.total, (props.page + 1) * props.pageSize);

  const pager = (
    <div className="pager">
      <button type="button" className="button secondary" disabled={props.page === 0} onClick={() => props.onPageChange(props.page - 1)}>
        <span className="flip">
          <Icon name="chevron" />
        </span>
        Previous
      </button>
      <span className="muted">
        {firstShown}–{lastShown} of {props.total} · page {props.page + 1} of {pageCount}
      </span>
      <button
        type="button"
        className="button secondary"
        disabled={props.page + 1 >= pageCount}
        onClick={() => props.onPageChange(props.page + 1)}
      >
        Next <Icon name="chevron" />
      </button>
    </div>
  );

  if (props.total === 0) {
    return null;
  }
  return (
    <section className="preview">
      {pager}
      {props.entries.map((entry) => (
        <div key={entry.index} className="entry">
          <EntryHeader entry={entry} />
          {entry.kind === "duplicate" ? (
            <GroupCard group={entry.details as PreviewGroup} />
          ) : entry.kind === "rule" ? (
            <RuleCard match={entry.details as PreviewCopy} />
          ) : (
            <CodeCard code={entry.details as PreviewCopy} />
          )}
          {(entry.status === "found" || entry.status === "ignored") && (
            <label className="ignore-row">
              <input
                type="checkbox"
                checked={entry.status === "ignored"}
                onChange={(event) => props.onIgnoreChange(entry.index, event.target.checked)}
              />
              <span>
                Ignore{" "}
                <span className="muted">
                  {entry.kind === "duplicate"
                    ? "— don't move these, and never treat these emails as duplicates again"
                    : entry.kind === "rule"
                      ? "— never apply this rule to this email"
                      : "— don't move this email, now or on later runs"}
                </span>
              </span>
            </label>
          )}
        </div>
      ))}
      {props.entries.length > 3 && pager}
    </section>
  );
}
