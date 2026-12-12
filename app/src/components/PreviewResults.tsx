import type { PreviewCopy, PreviewGroup } from "../engine";
import { StatusPill } from "./ui";

export function formatDate(isoTime: string): string {
  const date = new Date(isoTime);
  return Number.isNaN(date.getTime()) ? isoTime : date.toLocaleString(undefined, { dateStyle: "medium", timeStyle: "short" });
}

export function CopyDetails(props: { copy: PreviewCopy }) {
  const { copy } = props;
  return (
    <div className={copy.kept ? "preview-copy kept" : "preview-copy"}>
      <div className="preview-copy-heading">
        <span className="preview-copy-account">{copy.accountAddress}</span>
        {copy.kept ? <StatusPill tone="success">Kept</StatusPill> : <StatusPill tone="accent">Moves</StatusPill>}
        {!copy.kept && copy.matchPercent !== undefined && (
          <span className="match-percent" title="How much of this email's body matches the kept copy">
            {copy.matchPercent}%
          </span>
        )}
      </div>
      <dl className="preview-fields">
        <dt>Sender</dt>
        <dd>{copy.sender || "(none)"}</dd>
        <dt>Subject</dt>
        <dd>{copy.subject || "(no subject)"}</dd>
      </dl>
      <div className="preview-copy-place">
        {copy.folder} · {formatDate(copy.received)}
      </div>
    </div>
  );
}

export function GroupCard(props: { group: PreviewGroup }) {
  const { group } = props;
  return (
    <article className="card preview-group">
      <div className="preview-row">
        <span className="preview-label">Accounts</span>
        <span className="preview-accounts">{group.accounts.join(", ")}</span>
      </div>
      <div className="preview-row">
        <span className="preview-label">Message</span>
        <blockquote className="preview-message">
          {group.bodyLines.length > 0 ? group.bodyLines.map((line, index) => <div key={index}>{line}</div>) : <em>(no text)</em>}
        </blockquote>
      </div>
      <div className="preview-copies">
        {group.copies.map((copy, index) => (
          <CopyDetails key={index} copy={copy} />
        ))}
      </div>
    </article>
  );
}
