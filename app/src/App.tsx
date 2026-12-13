import { useEffect, useMemo, useState } from "react";
import { AccountsPage } from "./components/AccountsPage";
import { HelpPage } from "./components/HelpPage";
import { CleanPage } from "./components/CleanPage";
import { MoveBackPage } from "./components/MoveBackPage";
import { RulesPage } from "./components/RulesPage";
import { SmartMatchingPage } from "./components/SmartMatchingPage";
import { Icon } from "./components/ui";
import {
  checkSettings,
  fetchSecretStatus,
  readSettingsText,
  saveAccountSecret,
  saveGeminiKey,
  settingsLocation,
  writeSettingsText,
  type SecretStatus,
} from "./engine";
import {
  createDefaultSettings,
  findMigratedAccounts,
  findSettingsProblems,
  makeAccountName,
  normalizeSettings,
  serializeSettings,
  type Settings,
} from "./settings";

type PageName = "accounts" | "rules" | "smart" | "clean" | "moveBack" | "help";

type NavigationEntry = { name: PageName; label: string; icon: string };

// The pages used every time sit at the top level; everything that is set up once lives
// under the collapsible Settings group.
const mainPages: NavigationEntry[] = [
  { name: "clean", label: "Clean", icon: "play" },
  { name: "moveBack", label: "Move back", icon: "undo" },
];

const settingsPages: NavigationEntry[] = [
  { name: "accounts", label: "Accounts", icon: "accounts" },
  { name: "rules", label: "Cleaning rules", icon: "rules" },
  { name: "smart", label: "Smart matching", icon: "sparkle" },
];

const helpPage: NavigationEntry = { name: "help", label: "Help", icon: "help" };

const isSettingsPage = (name: PageName) => settingsPages.some((entry) => entry.name === name);

export default function App() {
  const [page, setPage] = useState<PageName>("clean");
  const [settingsExpanded, setSettingsExpanded] = useState(false);
  const [savedSettings, setSavedSettings] = useState<Settings | null>(null);
  const [settings, setSettings] = useState<Settings>(createDefaultSettings());
  const [pendingPasswords, setPendingPasswords] = useState<Record<string, string>>({});
  const [pendingGeminiKey, setPendingGeminiKey] = useState("");
  const [secretStatus, setSecretStatus] = useState<SecretStatus>({ gemini: false, accounts: {} });
  const [location, setLocation] = useState("");
  const [saving, setSaving] = useState(false);
  const [saveError, setSaveError] = useState<string | null>(null);
  const [savedMessage, setSavedMessage] = useState(false);
  const [migratedAccounts, setMigratedAccounts] = useState<string[]>([]);

  const refreshSecretStatus = () => fetchSecretStatus().then(setSecretStatus).catch(() => undefined);

  useEffect(() => {
    settingsLocation().then(setLocation);
    readSettingsText()
      .then((text) => {
        const raw = text ? JSON.parse(text) : {};
        // The saved state is the file as it is; the draft has any upgrades, so they show as
        // unsaved changes and reach the engine only when saved.
        const loaded = normalizeSettings(raw);
        setSavedSettings(normalizeSettings(raw, false));
        setSettings(loaded);
        // Until an account is set up there is nothing to clean, so start where it is set up.
        if (loaded.accounts.length === 0) {
          setPage("accounts");
          setSettingsExpanded(true);
        }
        const migrated = findMigratedAccounts(raw);
        setMigratedAccounts(migrated);
        if (text) {
          fetchSecretStatus()
            .then((status) => {
              // A migrated account's old password says nothing about its new sign-in.
              for (const name of migrated) status.accounts[name] = false;
              setSecretStatus(status);
            })
            .catch(() => undefined);
        }
      })
      .catch((error) => setSaveError(`Cannot read the settings: ${error}`));
  }, []);

  const settingsChanged = useMemo(
    () => savedSettings !== null && serializeSettings(settings) !== serializeSettings(savedSettings),
    [settings, savedSettings],
  );
  const hasUnsavedChanges =
    settingsChanged || Object.values(pendingPasswords).some((password) => password !== "") ||
    pendingGeminiKey !== "";
  const problems = findSettingsProblems(settings, secretStatus.googleSignInAvailable ?? true);

  const discard = () => {
    if (savedSettings) setSettings(savedSettings);
    setPendingPasswords({});
    setPendingGeminiKey("");
    setSaveError(null);
  };

  const save = async () => {
    if (problems.length > 0) return;
    setSaving(true);
    setSaveError(null);
    try {
      // New accounts get a readable internal name from their email address.
      const savedNames = new Set(savedSettings?.accounts.map((account) => account.name) ?? []);
      const renamedPasswords: Record<string, string> = {};
      let masterAccount = settings.masterAccount;
      const usedNames = settings.accounts.filter((account) => savedNames.has(account.name)).map((account) => account.name);
      const accounts = settings.accounts.map((account) => {
        let name = account.name;
        if (!savedNames.has(account.name)) {
          name = makeAccountName(account.emailAddress, usedNames);
          usedNames.push(name);
          if (masterAccount === account.name) masterAccount = name;
        }
        if (pendingPasswords[account.name]) renamedPasswords[name] = pendingPasswords[account.name];
        return { ...account, name };
      });
      const toSave = { ...settings, accounts, masterAccount };

      await writeSettingsText(serializeSettings(toSave));
      const engineProblem = await checkSettings();
      if (engineProblem) throw new Error(engineProblem);
      for (const [accountName, password] of Object.entries(renamedPasswords)) {
        await saveAccountSecret(accountName, password);
      }
      if (pendingGeminiKey) await saveGeminiKey(pendingGeminiKey);

      setSavedSettings(toSave);
      setSettings(toSave);
      setPendingPasswords({});
      setPendingGeminiKey("");
      setMigratedAccounts([]);
      await refreshSecretStatus();
      setSavedMessage(true);
      setTimeout(() => setSavedMessage(false), 2500);
    } catch (error) {
      setSaveError(error instanceof Error ? error.message : String(error));
    }
    setSaving(false);
  };

  if (savedSettings === null) {
    return <div className="loading">{saveError ?? "Loading…"}</div>;
  }

  return (
    <div className="app">
      <nav className="sidebar">
        <div className="brand">
          <span className="brand-mark">
            <Icon name="mail" size={20} />
          </span>
          <span className="brand-name">Email Cleaner</span>
        </div>
        <ul className="navigation">
          {mainPages.map((item) => (
            <li key={item.name}>
              <button type="button" className={page === item.name ? "navigation-item active" : "navigation-item"} onClick={() => setPage(item.name)}>
                <Icon name={item.icon} />
                {item.label}
              </button>
            </li>
          ))}
          <li>
            <button
              type="button"
              className={!settingsExpanded && isSettingsPage(page) ? "navigation-item active" : "navigation-item"}
              aria-expanded={settingsExpanded}
              onClick={() => setSettingsExpanded(!settingsExpanded)}
            >
              <Icon name="settings" />
              Settings
              <span className={settingsExpanded ? "navigation-chevron expanded" : "navigation-chevron"}>
                <Icon name="chevron" size={16} />
              </span>
            </button>
            {settingsExpanded && (
              <ul className="navigation navigation-group">
                {settingsPages.map((item) => (
                  <li key={item.name}>
                    <button type="button" className={page === item.name ? "navigation-item active" : "navigation-item"} onClick={() => setPage(item.name)}>
                      <Icon name={item.icon} />
                      {item.label}
                    </button>
                  </li>
                ))}
              </ul>
            )}
          </li>
          <li>
            <button type="button" className={page === helpPage.name ? "navigation-item active" : "navigation-item"} onClick={() => setPage(helpPage.name)}>
              <Icon name={helpPage.icon} />
              {helpPage.label}
            </button>
          </li>
        </ul>
        <div className="sidebar-footer" title={location}>
          Settings file
          <code>{location}</code>
        </div>
      </nav>

      <main className="content">
        {(secretStatus.movedFromKeychain ?? 0) > 0 && (
          <div className="page-notice">
            <div className="notice">
              Moved {secretStatus.movedFromKeychain} saved {secretStatus.movedFromKeychain === 1 ? "password" : "passwords and sign-ins"} out of
              the Keychain. Email Cleaner won't ask for your Mac password again.
            </div>
          </div>
        )}
        {page === "accounts" && (
          <AccountsPage
            settings={settings}
            onChange={setSettings}
            secretStatus={secretStatus}
            googleSignInAvailable={secretStatus.googleSignInAvailable ?? false}
            pendingPasswords={pendingPasswords}
            onPasswordChange={(accountName, password) => setPendingPasswords({ ...pendingPasswords, [accountName]: password })}
            hasUnsavedChanges={hasUnsavedChanges}
          />
        )}
        {page === "rules" && <RulesPage settings={settings} onChange={setSettings} hasUnsavedChanges={hasUnsavedChanges} />}
        {page === "smart" && (
          <SmartMatchingPage
            settings={settings}
            onChange={setSettings}
            hasSavedKey={secretStatus.gemini}
            pendingKey={pendingGeminiKey}
            onKeyChange={setPendingGeminiKey}
          />
        )}
        {page === "moveBack" && <MoveBackPage />}
        {page === "help" && (
          <HelpPage
            onOpen={(destination) => {
              if (isSettingsPage(destination)) setSettingsExpanded(true);
              setPage(destination);
            }}
          />
        )}
        {page === "clean" && <CleanPage settings={settings} hasUnsavedChanges={hasUnsavedChanges} hasProblems={problems.length > 0} />}

        {(hasUnsavedChanges || saveError || savedMessage) && (
          <div className="save-bar">
            <div className="save-bar-message">
              {saveError ? (
                <span className="text-danger">{saveError}</span>
              ) : savedMessage && !hasUnsavedChanges ? (
                <span className="text-success">
                  <Icon name="check" /> Saved
                </span>
              ) : migratedAccounts.length > 0 && problems.length === 0 ? (
                <span>Your Gmail account now uses Sign in with Google. Save, then sign in to start using it.</span>
              ) : problems.length > 0 ? (
                <span className="text-warning">{problems[0]}</span>
              ) : (
                <span>You have unsaved changes.</span>
              )}
            </div>
            {hasUnsavedChanges && (
              <div className="save-bar-actions">
                <button type="button" className="button secondary" onClick={discard} disabled={saving}>
                  Discard
                </button>
                <button type="button" className="button primary" onClick={save} disabled={saving || problems.length > 0}>
                  {saving ? <span className="spinner light" /> : null}
                  Save changes
                </button>
              </div>
            )}
          </div>
        )}
      </main>
    </div>
  );
}
