import type { Settings } from "../settings";
import { openExternal } from "../engine";
import { Disclosure, Icon, StatusPill, TextField, Toggle } from "./ui";

export function SmartMatchingPage(props: {
  settings: Settings;
  onChange: (settings: Settings) => void;
  hasSavedKey: boolean;
  pendingKey: string;
  onKeyChange: (key: string) => void;
}) {
  const { settings, onChange } = props;
  const gemini = settings.gemini;
  const setGemini = (change: Partial<Settings["gemini"]>) => onChange({ ...settings, gemini: { ...gemini, ...change } });

  return (
    <div className="page">
      <header className="page-header">
        <div>
          <h1>Smart matching</h1>
          <p>Google Gemini catches what exact matching misses.</p>
        </div>
      </header>

      <section className="card">
        <Toggle
          label="Use Gemini"
          description="Scores email bodies that look alike but are not identical, instead of the word-by-word comparison, and confirms which emails are really verification codes."
          checked={gemini.enabled}
          onChange={(enabled) => setGemini({ enabled })}
        />
      </section>

      {gemini.enabled && (
        <section className="card">
          <h2 className="card-title">Smart match level</h2>
          <p className="card-description">
            Saves Gemini requests. Emails that look alike are compared word by word first. At or above the match threshold (
            {settings.matchThreshold}%) they are duplicates right away; between this level and the threshold, Gemini decides;
            below this level, they are not duplicates. Leave it empty to send every look-alike pair to Gemini.
          </p>
          <div className="field">
            <span className="field-label">Ask Gemini when the word-by-word match is at least</span>
            <div className="range-value">
              <input
                className="input number"
                type="number"
                min={1}
                max={settings.matchThreshold - 1}
                placeholder="—"
                value={gemini.smartMatchLevel ?? ""}
                onChange={(event) =>
                  setGemini({ smartMatchLevel: event.target.value === "" ? null : Math.max(1, Math.min(99, Number(event.target.value))) })
                }
              />
              <span>% (and below {settings.matchThreshold}%)</span>
            </div>
          </div>
        </section>
      )}

      <section className={gemini.enabled ? "card" : "card dimmed"}>
        <h2 className="card-title">
          API key {props.hasSavedKey && <StatusPill tone="success">Saved</StatusPill>}
        </h2>
        <TextField
          label="Gemini API key"
          type="password"
          value={props.pendingKey}
          placeholder={props.hasSavedKey ? "•••••••• saved on this computer" : "Paste your key"}
          autoComplete="new-password"
          monospace
          hint={
            <>
              Saved in a file only your user account on this computer can read.{" "}
              <button type="button" className="link" onClick={() => openExternal("https://aistudio.google.com/apikey")}>
                Get a key from Google AI Studio <Icon name="external" size={13} />
              </button>
            </>
          }
          onChange={props.onKeyChange}
        />
        <div className="notice">
          With smart matching on, Google receives the body text of look-alike emails (no headers), and the sender,
          subject, date and body of old emails that contain a verification-code phrase.
        </div>
        <Disclosure title="Advanced">
          <div className="field-grid">
            <TextField label="Model" value={gemini.model} placeholder="gemini-flash-latest" monospace onChange={(model) => setGemini({ model: model.trim() })} />
            <TextField
              label="Characters per email"
              type="number"
              value={String(gemini.maximumCharactersPerMessage)}
              hint="How much of each body is sent."
              onChange={(value) => setGemini({ maximumCharactersPerMessage: Math.max(200, Number(value) || 4000) })}
            />
          </div>
          <TextField
            label="API key environment variable"
            value={gemini.apiKeyEnvironmentVariable}
            placeholder="GEMINI_API_KEY"
            monospace
            hint="When this variable is set, it is used instead of the saved key."
            onChange={(value) => setGemini({ apiKeyEnvironmentVariable: value.trim() })}
          />
        </Disclosure>
      </section>
    </div>
  );
}
