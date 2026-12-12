import { useState } from "react";
import type { Settings } from "../settings";
import { fetchFolders } from "../engine";
import { defaultExcludedFolders, defaultVerificationPhrases } from "../settings";
import { RulesEditor } from "./RulesEditor";
import { ChipEditor, Disclosure, Tabs, TextField, Toggle } from "./ui";

export function RulesPage(props: { settings: Settings; onChange: (settings: Settings) => void; hasUnsavedChanges: boolean }) {
  const { settings, onChange } = props;
  const days = settings.verificationCodeMaximumAgeDays;
  return (
    <div className="page">
      <header className="page-header">
        <div>
          <h1>Cleaning rules</h1>
          <p>What gets moved, and where it goes. Nothing is ever deleted: you empty the Duplicates folder yourself.</p>
        </div>
      </header>

      <section className="card">
        <h2 className="card-title">Duplicates</h2>
        <p className="card-description">
          Emails whose bodies match are duplicates, in any account or folder, even when the sender, subject and date
          differ. The master account's copy is
          kept; otherwise the oldest copy is kept.
        </p>
        <div className="field">
          <span className="field-label">Match threshold</span>
          <div className="range-row">
            <input
              type="range"
              min={50}
              max={100}
              value={settings.matchThreshold}
              onChange={(event) => onChange({ ...settings, matchThreshold: Number(event.target.value) })}
            />
            <div className="range-value">
              <input
                className="input number"
                type="number"
                min={1}
                max={100}
                value={settings.matchThreshold}
                onChange={(event) =>
                  onChange({ ...settings, matchThreshold: Math.min(100, Math.max(1, Number(event.target.value) || 90)) })
                }
              />
              <span>%</span>
            </div>
          </div>
          <div className="field-hint">
            Identical bodies always match. Bodies that only look alike match when at least this much of them is the
            same: word by word, or Gemini's score when smart matching is on. Use 100% for exact matches only.
          </div>
        </div>
<DuplicatesFolderField settings={settings} onChange={onChange} hasUnsavedChanges={props.hasUnsavedChanges} />
      </section>

      <section className="card">
        <h2 className="card-title">Batches</h2>
        <p className="card-description">
          Runs work back from today one period at a time, so you see results right away. Duplicates are only matched
          within the same period.
        </p>
        <div className="field">
          <span className="field-label">Period</span>
          <Tabs
            value={settings.batchWindow}
            onChange={(batchWindow) => onChange({ ...settings, batchWindow })}
            options={[
              { value: "day", label: "1 day" },
              { value: "week", label: "1 week" },
              { value: "month", label: "1 month" },
            ]}
          />
        </div>
        <TextField
          label="Results per page"
          type="number"
          value={String(settings.resultsPerPage)}
          hint="How many results arrive at a time and show on each page."
          onChange={(value) => onChange({ ...settings, resultsPerPage: Math.min(500, Math.max(1, Number(value) || 20)) })}
        />
      </section>

      <section className="card">
        <h2 className="card-title">Verification codes</h2>
        <p className="card-description">One-time codes are only useful for a few minutes, so old ones are moved too.</p>
        <div className="field">
          <span className="field-label">Move verification codes older than</span>
          <div className="range-row">
            <input
              type="range"
              min={0}
              max={90}
              value={days}
              onChange={(event) => onChange({ ...settings, verificationCodeMaximumAgeDays: Number(event.target.value) })}
            />
            <div className="range-value">
              <input
                className="input number"
                type="number"
                min={0}
                value={days}
                onChange={(event) =>
                  onChange({ ...settings, verificationCodeMaximumAgeDays: Math.max(0, Number(event.target.value) || 0) })
                }
              />
              <span>{days === 1 ? "day" : "days"}</span>
            </div>
          </div>
        </div>
        <Disclosure title="Phrases that mark a verification code">
          <ChipEditor
            label="Phrases"
            values={settings.verificationPhrases}
            placeholder="Add a phrase and press Enter"
            hint={
              <>
                An email needs one of these in its subject or body. With smart matching on, Gemini also has to agree.{" "}
                <button type="button" className="link" onClick={() => onChange({ ...settings, verificationPhrases: [...defaultVerificationPhrases] })}>
                  Reset to defaults
                </button>
              </>
            }
            onChange={(values) => onChange({ ...settings, verificationPhrases: values })}
          />
        </Disclosure>
      </section>

      <section className="card">
        <h2 className="card-title">Emails to never clean</h2>
        <p className="card-description">
          Email from protected senders is never moved: not as a duplicate, not as a verification code and not by a rule.
        </p>
        <Toggle
          label="Never clean flagged emails"
          description="Flagged (Outlook) or starred (Gmail) emails are never moved as duplicates or old verification codes. Rules still apply to them, so a rule can use the Flagged condition."
          checked={settings.protectFlaggedEmails}
          onChange={(protectFlaggedEmails) => onChange({ ...settings, protectFlaggedEmails })}
        />
        <ChipEditor
          label="Protected senders"
          values={settings.protectedSenders}
          placeholder="Add an address or a domain and press Enter"
          hint="An address (boss@work.com) protects that sender; a domain (work.com) protects everyone at it, including its subdomains."
          onChange={(values) => onChange({ ...settings, protectedSenders: values })}
        />
      </section>

      <section className="card">
        <h2 className="card-title">Folders to skip</h2>
        <p className="card-description">
          Every folder is cleaned, including Sent and Drafts, except these. Deleted items and the Duplicates folder are
          always skipped.
        </p>
        <ChipEditor
          label="Skipped folders"
          values={settings.excludedFolders}
          placeholder="Add a folder name and press Enter"
          hint={
            <>
              Use a folder name (Archive), a path (Archive/2019), or a special folder: \Junk, \Trash, \Sent, \Drafts.{" "}
              <button type="button" className="link" onClick={() => onChange({ ...settings, excludedFolders: [...defaultExcludedFolders] })}>
                Reset to defaults
              </button>
            </>
          }
          onChange={(values) => onChange({ ...settings, excludedFolders: values })}
        />
      </section>
      <RulesEditor settings={settings} onChange={onChange} hasUnsavedChanges={props.hasUnsavedChanges} />
    </div>
  );
}

function DuplicatesFolderField(props: { settings: Settings; onChange: (settings: Settings) => void; hasUnsavedChanges: boolean }) {
  const { settings, onChange } = props;
  const [folders, setFolders] = useState<string[] | null>(null);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const master = settings.accounts.find((account) => account.name === settings.masterAccount);

  const loadFolders = async () => {
    setLoading(true);
    setError(null);
    try {
      const listed = await fetchFolders();
      setFolders(listed.filter((folder) => !["\\Trash", "\\Junk", "\\All", "\\Flagged", "\\Important"].includes(folder.specialUse)).map((folder) => folder.path));
    } catch (loadError) {
      setError(loadError instanceof Error ? loadError.message : String(loadError));
    }
    setLoading(false);
  };

  return (
    <div className="field">
      <span className="field-label">Duplicates folder</span>
      <div className="condition-row">
        <input
          className="input"
          value={settings.duplicatesFolderName}
          placeholder="Duplicates"
          onChange={(event) => onChange({ ...settings, duplicatesFolderName: event.target.value })}
        />
        {folders ? (
          <select
            className="input select"
            value={folders.includes(settings.duplicatesFolderName) ? settings.duplicatesFolderName : ""}
            onChange={(event) => event.target.value && onChange({ ...settings, duplicatesFolderName: event.target.value })}
          >
            <option value="">Choose a folder…</option>
            {folders.map((folder) => (
              <option key={folder} value={folder}>
                {folder}
              </option>
            ))}
          </select>
        ) : (
          <button type="button" className="button secondary" disabled={loading || props.hasUnsavedChanges || !master} onClick={loadFolders}>
            {loading ? <span className="spinner" /> : null} Choose from {master?.emailAddress ?? "the master account"}
          </button>
        )}
      </div>
      <label className="choice master-choice">
        <input
          type="checkbox"
          checked={settings.duplicatesInMasterAccount}
          onChange={(event) => onChange({ ...settings, duplicatesInMasterAccount: event.target.checked })}
        />
        On master account
      </label>
      <div className="field-hint">
        {settings.duplicatesInMasterAccount
          ? "Duplicates from every account go to this folder in the master account."
          : "Each account moves its duplicates to this folder in that same account."}{" "}
        Type a name to have it created at the top level, or choose an existing folder, including one inside another (such as
        Cleanup/Duplicates{settings.duplicatesInMasterAccount ? "" : ", which then has to exist in every account"}).
        {props.hasUnsavedChanges && !folders && " Save your changes to list the folders."}
      </div>
      {error && <div className="notice danger">{error}</div>}
    </div>
  );
}
