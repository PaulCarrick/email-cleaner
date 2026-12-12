import { useEffect, useState } from "react";
import { createRule, ruleActions, ruleConditionFields, type MailRule, type RuleConditionField, type Settings } from "../settings";
import { listenToEngine, testRule, type RuleTestResult } from "../engine";
import { Icon, Toggle } from "./ui";

// Outlook-style rules: when all conditions match, the action is applied. Checked top to bottom
// in the same pass as duplicates; drag a rule by its handle to change the order.
export function RulesEditor(props: { settings: Settings; onChange: (settings: Settings) => void; hasUnsavedChanges: boolean }) {
  const { settings, onChange } = props;
  const [draggedIndex, setDraggedIndex] = useState<number | null>(null);
  const [openIndex, setOpenIndex] = useState<number | null>(null);

  const setRules = (rules: MailRule[]) => onChange({ ...settings, rules });
  const updateRule = (index: number, change: Partial<MailRule>) =>
    setRules(settings.rules.map((rule, position) => (position === index ? { ...rule, ...change } : rule)));

  const moveRule = (from: number, to: number) => {
    if (from === to) return;
    const rules = [...settings.rules];
    const [moved] = rules.splice(from, 1);
    rules.splice(to, 0, moved);
    setRules(rules);
    setOpenIndex(null);
  };

  return (
    <section className="card">
      <div className="run-header">
        <div>
          <h2 className="card-title">Rules</h2>
          <p className="card-description rules-description">
            Like Outlook rules: when every condition matches, the action is applied. Rules are checked from top to bottom
            during Preview and Clean, and they win over duplicates. Matches show in Preview with Ignore and Move back, like
            duplicates. Nothing is ever deleted for good: Delete moves email to Deleted Items.
          </p>
        </div>
        <button
          type="button"
          className="button secondary"
          onClick={() => {
            setRules([...settings.rules, createRule(settings.rules.map((rule) => rule.name))]);
            setOpenIndex(settings.rules.length);
          }}
        >
          <Icon name="plus" /> Add rule
        </button>
      </div>

      {settings.rules.length === 0 && <p className="muted">No rules yet.</p>}
      <ol className="rule-list">
        {settings.rules.map((rule, index) => (
          <li
            key={index}
            className={draggedIndex === index ? "rule-card dragging" : "rule-card"}
            onDragOver={(event) => event.preventDefault()}
            onDrop={() => {
              if (draggedIndex !== null) moveRule(draggedIndex, index);
              setDraggedIndex(null);
            }}
          >
            <div className="rule-header">
              <span
                className="drag-handle"
                draggable
                title="Drag to change the order"
                onDragStart={() => setDraggedIndex(index)}
                onDragEnd={() => setDraggedIndex(null)}
              >
                ⋮⋮
              </span>
              <span className="rule-number">{index + 1}</span>
              <button type="button" className="rule-title" onClick={() => setOpenIndex(openIndex === index ? null : index)}>
                <span className={rule.enabled ? "" : "muted"}>{rule.name || "(no name)"}</span>
                <span className="muted rule-summary">{summarize(rule, settings)}</span>
              </button>
              <button
                type="button"
                role="switch"
                aria-checked={rule.enabled}
                title={rule.enabled ? "On" : "Off"}
                className={rule.enabled ? "switch on" : "switch"}
                onClick={() => updateRule(index, { enabled: !rule.enabled })}
              >
                <span className="switch-knob" />
              </button>
            </div>
            {openIndex === index && (
              <RuleDetails
                rule={rule}
                settings={settings}
                hasUnsavedChanges={props.hasUnsavedChanges}
                onChange={(change) => updateRule(index, change)}
                onRemove={() => {
                  setRules(settings.rules.filter((_, position) => position !== index));
                  setOpenIndex(null);
                }}
              />
            )}
          </li>
        ))}
      </ol>
    </section>
  );
}

function summarize(rule: MailRule, settings: Settings): string {
  const action = ruleActions.find((option) => option.value === rule.action)?.label ?? rule.action;
  const where =
    rule.accounts.length === 0
      ? "all accounts"
      : rule.accounts.map((name) => settings.accounts.find((account) => account.name === name)?.emailAddress ?? name).join(", ");
  const conditionCount = `${rule.conditions.length} ${rule.conditions.length === 1 ? "condition" : "conditions"}`;
  return `${conditionCount} · ${rule.action === "move" ? `Move to ${rule.folder || "…"}` : action} · ${where}`;
}

function RuleDetails(props: {
  rule: MailRule;
  settings: Settings;
  hasUnsavedChanges: boolean;
  onChange: (change: Partial<MailRule>) => void;
  onRemove: () => void;
}) {
  const { rule, onChange } = props;
  const [testing, setTesting] = useState(false);
  const [testResult, setTestResult] = useState<RuleTestResult | null>(null);
  const [testError, setTestError] = useState<string | null>(null);
  const [testProgress, setTestProgress] = useState("");
  const streamIdentifier = `test-rule-${rule.name}`;

  useEffect(() => {
    const unlisten = listenToEngine((line) => {
      if (line.stream_identifier === streamIdentifier && !line.line.startsWith("{")) setTestProgress(line.line);
    });
    return () => {
      unlisten.then((stop) => stop());
    };
  }, [streamIdentifier]);

  const setCondition = (position: number, change: { field?: RuleConditionField; value?: string }) =>
    onChange({
      conditions: rule.conditions.map((condition, index) => {
        if (index !== position) return condition;
        const updated = { ...condition, ...change };
        const yesOrNo = (field?: RuleConditionField) => field === "hasAttachments" || field === "flagged";
        if (yesOrNo(change.field)) updated.value = "true";
        else if (change.field && yesOrNo(condition.field)) updated.value = "";
        return updated;
      }),
    });

  const runTest = async () => {
    setTesting(true);
    setTestResult(null);
    setTestError(null);
    setTestProgress("");
    try {
      setTestResult(await testRule(rule.name, streamIdentifier));
    } catch (error) {
      setTestError(error instanceof Error ? error.message : String(error));
    }
    setTesting(false);
  };

  return (
    <div className="rule-details">
      <div className="field">
        <label className="field-label">Name</label>
        <input className="input" value={rule.name} onChange={(event) => onChange({ name: event.target.value })} />
      </div>

      <div className="field">
        <span className="field-label">When all of these are true</span>
        {rule.conditions.map((condition, position) => {
          const description = ruleConditionFields.find((field) => field.value === condition.field);
          return (
            <div key={position} className="condition-row">
              <select
                className="input select"
                value={condition.field}
                onChange={(event) => setCondition(position, { field: event.target.value as RuleConditionField })}
              >
                {ruleConditionFields.map((field) => (
                  <option key={field.value} value={field.value}>
                    {field.label}
                  </option>
                ))}
              </select>
              {condition.field === "hasAttachments" || condition.field === "flagged" ? (
                <select className="input select" value={condition.value} onChange={(event) => setCondition(position, { value: event.target.value })}>
                  <option value="true">Yes</option>
                  <option value="false">No</option>
                </select>
              ) : (
                <input
                  className="input"
                  type={condition.field === "olderThanDays" ? "number" : "text"}
                  min={condition.field === "olderThanDays" ? 1 : undefined}
                  value={condition.value}
                  placeholder={description?.placeholder}
                  onChange={(event) => setCondition(position, { value: event.target.value })}
                />
              )}
              <button
                type="button"
                className="icon-button"
                aria-label="Remove condition"
                onClick={() => onChange({ conditions: rule.conditions.filter((_, index) => index !== position) })}
              >
                ×
              </button>
            </div>
          );
        })}
        <div className="field-hint">Separate several values with commas to match any of them. Capitals don't matter.</div>
        <button
          type="button"
          className="link"
          onClick={() => onChange({ conditions: [...rule.conditions, { field: "subject", value: "" }] })}
        >
          <Icon name="plus" size={13} /> Add condition
        </button>
      </div>

      <div className="field">
        <span className="field-label">In these accounts</span>
        <div className="account-choices">
          <label className="choice">
            <input type="checkbox" checked={rule.accounts.length === 0} onChange={() => onChange({ accounts: [] })} />
            All accounts
          </label>
          {props.settings.accounts.map((account) => (
            <label key={account.name} className="choice">
              <input
                type="checkbox"
                checked={rule.accounts.includes(account.name)}
                onChange={(event) =>
                  onChange({
                    accounts: event.target.checked
                      ? [...rule.accounts, account.name]
                      : rule.accounts.filter((name) => name !== account.name),
                  })
                }
              />
              {account.emailAddress || account.name}
            </label>
          ))}
        </div>
      </div>

      <div className="field">
        <span className="field-label">Then</span>
        <div className="condition-row">
          <select
            className="input select"
            value={rule.action}
            onChange={(event) => onChange({ action: event.target.value as MailRule["action"] })}
          >
            {ruleActions.map((action) => (
              <option key={action.value} value={action.value}>
                {action.label}
              </option>
            ))}
          </select>
          {rule.action === "move" && (
            <input
              className="input"
              value={rule.folder}
              placeholder="Folder, such as Receipts or Archive/2026"
              onChange={(event) => onChange({ folder: event.target.value })}
            />
          )}
        </div>
        <div className="field-hint">
          The email stays in its own account. Archive uses the account's Archive folder (All Mail in Gmail); Mark as junk uses
          its Junk folder. A new top-level folder is created if needed.
        </div>
      </div>

      <Toggle
        label="Stop checking other rules"
        description="When this rule matches an email, rules further down are not checked for it."
        checked={rule.stopProcessing}
        onChange={(stopProcessing) => onChange({ stopProcessing })}
      />

      <div className="rule-footer">
        <button type="button" className="button secondary" disabled={testing || props.hasUnsavedChanges} onClick={runTest}>
          {testing ? <span className="spinner" /> : <Icon name="check" />} Test
        </button>
        <span className="field-hint">
          {props.hasUnsavedChanges
            ? "Save your changes to test this rule."
            : testing
              ? testProgress || "Checking the last 4 weeks…"
              : "Counts matches in the last 4 weeks. Nothing is changed."}
        </span>
        <button type="button" className="button danger-quiet rule-remove" onClick={props.onRemove}>
          <Icon name="trash" /> Remove rule
        </button>
      </div>
      {testError && <div className="notice danger">{testError}</div>}
      {testResult && (
        <div className="notice">
          <strong>
            {testResult.matched.toLocaleString()} of {testResult.scanned.toLocaleString()} emails from the last {testResult.weeks} weeks
            match.
          </strong>
          {testResult.examples.length > 0 && (
            <ul className="test-examples">
              {testResult.examples.slice(0, 8).map((example, index) => (
                <li key={index}>
                  "{example.subject}" from {example.sender} · {example.account} › {example.folder}
                </li>
              ))}
            </ul>
          )}
        </div>
      )}
    </div>
  );
}
