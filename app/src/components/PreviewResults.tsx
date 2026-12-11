import { useState } from "react";
import type { PreviewCopy, PreviewGroup, PreviewResult } from "../engine";
import { Icon, StatusPill } from "./ui";

const groupsPerPage = 50;

function formatDate(isoTime: string): string {
  const date = new Date(isoTime);
  return Number.isNaN(date.getTime()) ? isoTime : date.toLocaleString(undefined, { dateStyle: "medium", timeStyle: "short" });
}

function CopyDetails(props: { copy: PreviewCopy }) {
  const { copy } = props;
  return (
    <div className={copy.kept ? "preview-copy kept" : "preview-copy"}>
      <div className="preview-copy-heading">
        <span className="preview-copy-account">{copy.accountAddress}</span>
        {copy.kept ? <StatusPill tone="success">Kept</StatusPill> : <StatusPill tone="accent">Moves to Duplicates</StatusPill>}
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

function GroupCard(props: { group: PreviewGroup }) {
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

export function PreviewResults(props: { preview: PreviewResult; moving: boolean; disabled: boolean; onMove: () => void; onDiscard: () => void }) {
  const { preview } = props;
  const [shownGroups, setShownGroups] = useState(groupsPerPage);
  const groups = preview.duplicateGroups;

  return (
    <section className="preview">
      <div className="card preview-summary">
        <div>
          <h2 className="card-title">Preview</h2>
          <p className="card-description preview-summary-text">
            {preview.moveCount === 0
              ? "Nothing to move. Your mailboxes have no duplicates or old verification codes."
              : `${preview.duplicateCount} ${preview.duplicateCount === 1 ? "duplicate" : "duplicates"} in ${groups.length} ${
                  groups.length === 1 ? "group" : "groups"
                }, and ${preview.verificationCodes.length} old verification ${
                  preview.verificationCodes.length === 1 ? "code" : "codes"
                }. Nothing has been moved yet.`}
          </p>
        </div>
        <div className="preview-actions">
          <button type="button" className="button secondary" onClick={props.onDiscard} disabled={props.moving}>
            Close preview
          </button>
          {preview.moveCount > 0 && (
            <button type="button" className="button primary" onClick={props.onMove} disabled={props.moving || props.disabled}>
              {props.moving ? <span className="spinner light" /> : <Icon name="play" />}
              Move {preview.moveCount} {preview.moveCount === 1 ? "email" : "emails"}
            </button>
          )}
        </div>
      </div>

      {groups.length > 0 && <h2 className="section-title">Duplicates</h2>}
      {groups.slice(0, shownGroups).map((group, index) => (
        <GroupCard key={index} group={group} />
      ))}
      {groups.length > shownGroups && (
        <button type="button" className="button secondary show-more" onClick={() => setShownGroups(shownGroups + groupsPerPage)}>
          Show {Math.min(groupsPerPage, groups.length - shownGroups)} more of {groups.length - shownGroups}
        </button>
      )}

      {preview.verificationCodes.length > 0 && (
        <>
          <h2 className="section-title">Old verification codes</h2>
          <section className="card preview-codes">
            {preview.verificationCodes.map((code, index) => (
              <div key={index} className="preview-code">
                <div className="preview-code-subject">{code.subject || "(no subject)"}</div>
                <div className="muted">
                  {code.sender} · {code.accountAddress} · {code.folder} · {formatDate(code.received)}
                </div>
              </div>
            ))}
          </section>
        </>
      )}
    </section>
  );
}
