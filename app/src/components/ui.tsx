import { useId, useState, type ReactNode } from "react";

export function Field(props: { label: string; hint?: ReactNode; children: ReactNode; htmlFor?: string }) {
  return (
    <div className="field">
      <label className="field-label" htmlFor={props.htmlFor}>
        {props.label}
      </label>
      {props.children}
      {props.hint && <div className="field-hint">{props.hint}</div>}
    </div>
  );
}

export function TextField(props: {
  label: string;
  value: string;
  onChange: (value: string) => void;
  placeholder?: string;
  hint?: ReactNode;
  type?: "text" | "password" | "email" | "number";
  autoComplete?: string;
  monospace?: boolean;
}) {
  const identifier = useId();
  return (
    <Field label={props.label} hint={props.hint} htmlFor={identifier}>
      <input
        id={identifier}
        className={props.monospace ? "input monospace" : "input"}
        type={props.type ?? "text"}
        value={props.value}
        placeholder={props.placeholder}
        autoComplete={props.autoComplete ?? "off"}
        autoCorrect="off"
        autoCapitalize="off"
        data-1p-ignore
        data-lpignore="true"
        spellCheck={false}
        onChange={(event) => props.onChange(event.target.value)}
      />
    </Field>
  );
}

export function Toggle(props: { checked: boolean; onChange: (checked: boolean) => void; label: string; description?: ReactNode }) {
  const identifier = useId();
  return (
    <div className="toggle-row">
      <div>
        <label htmlFor={identifier} className="toggle-label">
          {props.label}
        </label>
        {props.description && <div className="field-hint">{props.description}</div>}
      </div>
      <button
        id={identifier}
        type="button"
        role="switch"
        aria-checked={props.checked}
        className={props.checked ? "switch on" : "switch"}
        onClick={() => props.onChange(!props.checked)}
      >
        <span className="switch-knob" />
      </button>
    </div>
  );
}

export function Tabs<T extends string>(props: { value: T; options: { value: T; label: string }[]; onChange: (value: T) => void }) {
  return (
    <div className="tabs" role="tablist">
      {props.options.map((option) => (
        <button
          key={option.value}
          type="button"
          role="tab"
          aria-selected={props.value === option.value}
          className={props.value === option.value ? "tab active" : "tab"}
          onClick={() => props.onChange(option.value)}
        >
          {option.label}
        </button>
      ))}
    </div>
  );
}

export function ChipEditor(props: { label: string; values: string[]; onChange: (values: string[]) => void; placeholder: string; hint?: ReactNode }) {
  const [draft, setDraft] = useState("");
  const identifier = useId();
  const addDraft = () => {
    const value = draft.trim();
    if (value && !props.values.includes(value)) {
      props.onChange([...props.values, value]);
    }
    setDraft("");
  };
  return (
    <Field label={props.label} hint={props.hint} htmlFor={identifier}>
      <div className="chip-editor">
        {props.values.map((value) => (
          <span className="chip" key={value}>
            {value}
            <button type="button" aria-label={`Remove ${value}`} onClick={() => props.onChange(props.values.filter((item) => item !== value))}>
              ×
            </button>
          </span>
        ))}
        <input
          id={identifier}
          className="chip-input"
          value={draft}
          placeholder={props.placeholder}
          spellCheck={false}
          onChange={(event) => setDraft(event.target.value)}
          onKeyDown={(event) => {
            if (event.key === "Enter" || event.key === ",") {
              event.preventDefault();
              addDraft();
            } else if (event.key === "Backspace" && draft === "" && props.values.length > 0) {
              props.onChange(props.values.slice(0, -1));
            }
          }}
          onBlur={addDraft}
        />
      </div>
    </Field>
  );
}

export function Disclosure(props: { title: string; children: ReactNode }) {
  const [open, setOpen] = useState(false);
  return (
    <div className={open ? "disclosure open" : "disclosure"}>
      <button type="button" className="disclosure-button" aria-expanded={open} onClick={() => setOpen(!open)}>
        <Icon name="chevron" />
        {props.title}
      </button>
      {open && <div className="disclosure-body">{props.children}</div>}
    </div>
  );
}

export function StatusPill(props: { tone: "success" | "neutral" | "warning" | "danger" | "accent"; children: ReactNode }) {
  return <span className={`pill ${props.tone}`}>{props.children}</span>;
}

const iconPaths: Record<string, string> = {
  accounts: "M16 19v-1a4 4 0 0 0-4-4H6a4 4 0 0 0-4 4v1M9 10a3.5 3.5 0 1 0 0-7 3.5 3.5 0 0 0 0 7Zm13 9v-1a4 4 0 0 0-3-3.87M15.5 3.13a3.5 3.5 0 0 1 0 6.74",
  rules: "M4 6h16M4 12h10M4 18h6M17 15l2 2 4-4",
  sparkle: "M12 3l1.9 5.1L19 10l-5.1 1.9L12 17l-1.9-5.1L5 10l5.1-1.9L12 3Zm7 12 .8 2.2L22 18l-2.2.8L19 21l-.8-2.2L16 18l2.2-.8L19 15Z",
  play: "M7 4.5v15l12-7.5-12-7.5Z",
  pause: "M8 5v14M16 5v14",
  plus: "M12 5v14M5 12h14",
  chevron: "M9 6l6 6-6 6",
  check: "M5 12.5l4.5 4.5L19 7",
  undo: "M9 14 4 9l5-5M4 9h10.5a5.5 5.5 0 0 1 0 11H11",
  mail: "M3 6.5A1.5 1.5 0 0 1 4.5 5h15A1.5 1.5 0 0 1 21 6.5v11a1.5 1.5 0 0 1-1.5 1.5h-15A1.5 1.5 0 0 1 3 17.5v-11Zm0 .5 9 6 9-6",
  trash: "M4 7h16M10 11v6M14 11v6M6 7l1 12a2 2 0 0 0 2 2h6a2 2 0 0 0 2-2l1-12M9 7V4h6v3",
  key: "M15 7a4 4 0 1 1-3.87 5H8v2H6v2H3v-3l5.13-5.13A4 4 0 0 1 15 7Zm1 3h.01",
  settings: "M12.22 2h-.44a2 2 0 0 0-2 2v.18a2 2 0 0 1-1 1.73l-.43.25a2 2 0 0 1-2 0l-.15-.08a2 2 0 0 0-2.73.73l-.22.38a2 2 0 0 0 .73 2.73l.15.1a2 2 0 0 1 1 1.72v.51a2 2 0 0 1-1 1.74l-.15.09a2 2 0 0 0-.73 2.73l.22.38a2 2 0 0 0 2.73.73l.15-.08a2 2 0 0 1 2 0l.43.25a2 2 0 0 1 1 1.73V20a2 2 0 0 0 2 2h.44a2 2 0 0 0 2-2v-.18a2 2 0 0 1 1-1.73l.43-.25a2 2 0 0 1 2 0l.15.08a2 2 0 0 0 2.73-.73l.22-.39a2 2 0 0 0-.73-2.73l-.15-.08a2 2 0 0 1-1-1.74v-.5a2 2 0 0 1 1-1.74l.15-.09a2 2 0 0 0 .73-2.73l-.22-.38a2 2 0 0 0-2.73-.73l-.15.08a2 2 0 0 1-2 0l-.43-.25a2 2 0 0 1-1-1.73V4a2 2 0 0 0-2-2ZM15 12a3 3 0 1 1-6 0 3 3 0 0 1 6 0Z",
  help: "M12 21a9 9 0 1 0 0-18 9 9 0 0 0 0 18ZM9.1 9a3 3 0 0 1 5.8 1c0 2-3 3-3 3M12 17h.01",
  external: "M14 4h6v6M20 4l-9 9M18 14v5a1 1 0 0 1-1 1H5a1 1 0 0 1-1-1V7a1 1 0 0 1 1-1h5",
};

export function Icon(props: { name: keyof typeof iconPaths | string; size?: number }) {
  const size = props.size ?? 18;
  return (
    <svg className="icon" width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth={1.8} strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
      <path d={iconPaths[props.name] ?? ""} />
    </svg>
  );
}
