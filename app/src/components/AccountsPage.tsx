import { useEffect, useState } from "react";
import {
  accountServer,
  accountTypes,
  defaultImapPort,
  defaultKeychainService,
  defaultMicrosoftScopes,
  accountUsesPassword,
  detectAccountType,
  makeAccountName,
  type AccountSettings,
  type AccountType,
  type ProviderSettings,
  type Settings,
} from "../settings";
import {
  findDeviceSignIn,
  listenToEngine,
  openExternal,
  testConnection,
  type BrowserSignIn,
  type ConnectionResult,
  type SecretStatus,
} from "../engine";
import { SignInCard } from "./SignInCard";
import { Disclosure, Icon, StatusPill, Tabs, TextField, Toggle } from "./ui";

interface Props {
  settings: Settings;
  onChange: (settings: Settings) => void;
  secretStatus: SecretStatus;
  pendingPasswords: Record<string, string>;
  onPasswordChange: (accountName: string, password: string) => void;
  googleSignInAvailable: boolean;
  hasUnsavedChanges: boolean;
}

export function AccountsPage(props: Props) {
  const { settings } = props;
  // Selected by position: a new account gets its final name from its email address when saved.
  const [selectedIndex, setSelectedIndex] = useState(0);
  const selected = settings.accounts[Math.min(selectedIndex, settings.accounts.length - 1)];

  const updateAccount = (name: string, change: (account: AccountSettings) => AccountSettings) => {
    props.onChange({
      ...settings,
      accounts: settings.accounts.map((account) => (account.name === name ? change(account) : account)),
    });
  };

  const addAccount = () => {
    const name = makeAccountName(
      "new-account",
      settings.accounts.map((account) => account.name),
    );
    const account: AccountSettings = { name, emailAddress: "", provider: "outlook", accountType: "outlook", providerSettings: {} };
    props.onChange({
      ...settings,
      accounts: [...settings.accounts, account],
      masterAccount: settings.masterAccount || name,
    });
    setSelectedIndex(settings.accounts.length);
  };

  const removeAccount = (name: string) => {
    const accounts = settings.accounts.filter((account) => account.name !== name);
    props.onChange({
      ...settings,
      accounts,
      masterAccount: settings.masterAccount === name ? (accounts[0]?.name ?? "") : settings.masterAccount,
    });
    setSelectedIndex(0);
  };

  const usesMicrosoft = settings.accounts.some((account) => account.provider === "outlook");

  return (
    <div className="page">
      <header className="page-header">
        <div>
          <h1>Accounts</h1>
          <p>The mailboxes to clean. Copies are kept in the master account, and everything moved goes to its Duplicates folder.</p>
        </div>
      </header>

      <div className="accounts-layout">
        <aside className="account-list">
          {settings.accounts.map((account, index) => (
            <button
              key={account.name}
              type="button"
              className={account.name === selected?.name ? "account-item selected" : "account-item"}
              onClick={() => setSelectedIndex(index)}
            >
              <span className="avatar">{(account.emailAddress || "?").charAt(0).toUpperCase()}</span>
              <span className="account-item-text">
                <span className="account-item-address">{account.emailAddress || "New account"}</span>
                <span className="account-item-type">{accountTypes[account.accountType ?? "outlook"].label}</span>
              </span>
              {account.name === settings.masterAccount && <StatusPill tone="accent">Master</StatusPill>}
            </button>
          ))}
          <button type="button" className="add-account" onClick={addAccount}>
            <Icon name="plus" /> Add account
          </button>
        </aside>

        <section className="account-editor card">
          {selected ? (
            <AccountEditor
              key={selected.name}
              account={selected}
              isMaster={selected.name === settings.masterAccount}
              onMakeMaster={() => props.onChange({ ...settings, masterAccount: selected.name })}
              onChange={(change) => updateAccount(selected.name, change)}
              onRemove={() => removeAccount(selected.name)}
              hasSecret={props.secretStatus.accounts[selected.name] ?? false}
              pendingPassword={props.pendingPasswords[selected.name] ?? ""}
              onPasswordChange={(password) => props.onPasswordChange(selected.name, password)}
              hasUnsavedChanges={props.hasUnsavedChanges}
              googleSignInAvailable={props.googleSignInAvailable}
            />
          ) : (
            <div className="empty-state">
              <Icon name="mail" size={32} />
              <h2>No accounts yet</h2>
              <p>Add the mailboxes you want to clean. The first one becomes the master account.</p>
              <button type="button" className="button primary" onClick={addAccount}>
                <Icon name="plus" /> Add account
              </button>
            </div>
          )}
        </section>
      </div>

      {usesMicrosoft && (
        <section className="card">
          <h2 className="card-title">Microsoft sign-in</h2>
          <p className="card-description">
            Outlook accounts sign in through an app you register once with Microsoft. The README explains how in five steps.
          </p>
          <TextField
            label="Application (client) ID"
            value={settings.microsoft.applicationClientIdentifier}
            placeholder="00000000-0000-0000-0000-000000000000"
            monospace
            onChange={(value) => props.onChange({ ...settings, microsoft: { ...settings.microsoft, applicationClientIdentifier: value.trim() } })}
          />
          <Disclosure title="Advanced">
            <TextField
              label="Tenant"
              value={settings.microsoft.tenant}
              placeholder="common"
              hint="Use common for a mix of personal and work accounts, or consumers for personal accounts only."
              onChange={(value) => props.onChange({ ...settings, microsoft: { ...settings.microsoft, tenant: value.trim() || "common" } })}
            />
          </Disclosure>
        </section>
      )}
    </div>
  );
}

interface EditorProps {
  account: AccountSettings;
  isMaster: boolean;
  onMakeMaster: () => void;
  onChange: (change: (account: AccountSettings) => AccountSettings) => void;
  onRemove: () => void;
  hasSecret: boolean;
  pendingPassword: string;
  onPasswordChange: (password: string) => void;
  hasUnsavedChanges: boolean;
  googleSignInAvailable: boolean;
}

function AccountEditor(props: EditorProps) {
  const { account } = props;
  const [tab, setTab] = useState<"basic" | "advanced">("basic");
  const type = accountTypes[account.accountType ?? "outlook"];
  const providerSettings = account.providerSettings ?? {};
  const usesPassword = accountUsesPassword(account);
  const isGmail = account.accountType === "gmail";

  // Gmail can sign in with Google (when this build has it) or with an app password.
  const setGmailMethod = (method: "google" | "password") =>
    props.onChange((current) => ({
      ...current,
      provider: method === "google" ? "gmail" : "imap",
      providerSettings: { ...(current.providerSettings ?? {}), host: accountTypes.gmail.defaultHost },
    }));

  const setProviderSetting = (key: keyof ProviderSettings, value: string | number | undefined) =>
    props.onChange((current) => ({ ...current, providerSettings: { ...(current.providerSettings ?? {}), [key]: value } }));

  const changeType = (accountType: AccountType, emailAddress?: string) =>
    props.onChange((current) => {
      const description = accountTypes[accountType];
      const host = accountType === "imap" ? "" : description.defaultHost;
      // Gmail always starts with Sign in with Google; an app password is only chosen by hand.
      const provider = description.provider;
      return {
        ...current,
        emailAddress: emailAddress ?? current.emailAddress,
        accountType,
        provider,
        providerSettings: { ...(current.providerSettings ?? {}), host: accountType === "outlook" ? undefined : host },
      };
    });

  return (
    <div className="editor">
      <div className="editor-header">
        <div className="avatar large">{(account.emailAddress || "?").charAt(0).toUpperCase()}</div>
        <div className="editor-heading">
          <h2>{account.emailAddress || "New account"}</h2>
          <span className="muted">
            {type.label} · {accountServer(account) || "server not set"}
          </span>
        </div>
        <Tabs
          value={tab}
          onChange={setTab}
          options={[
            { value: "basic", label: "Basic" },
            { value: "advanced", label: "Advanced" },
          ]}
        />
      </div>

      {tab === "basic" ? (
        <div className="editor-body">
          <div className="field">
            <span className="field-label">Account type</span>
            <div className="type-options">
              {(Object.keys(accountTypes) as AccountType[]).map((key) => (
                <button
                  key={key}
                  type="button"
                  className={account.accountType === key ? "type-option selected" : "type-option"}
                  onClick={() => changeType(key)}
                >
                  <span className="type-option-title">{accountTypes[key].label}</span>
                  <span className="type-option-description">{accountTypes[key].description}</span>
                </button>
              ))}
            </div>
          </div>

          <TextField
            label="Email address"
            type="email"
            value={account.emailAddress}
            placeholder="you@example.com"
            onChange={(value) => {
              const emailAddress = value.trim();
              // Pick the matching account type for well-known domains, unless a server was set by hand.
              const detected = detectAccountType(emailAddress);
              const hostSetByHand = account.accountType === "imap" && !!providerSettings.host;
              if (detected && detected !== account.accountType && !hostSetByHand) {
                changeType(detected, emailAddress);
              } else {
                props.onChange((current) => ({ ...current, emailAddress }));
              }
            }}
          />

          {isGmail && !props.googleSignInAvailable && !usesPassword && (
            <p className="field-hint">
              This copy of Email Cleaner was built without Sign in with Google, so this account can't sign in yet.
              Install the latest Email Cleaner to sign in with Google.
            </p>
          )}

          {isGmail && props.googleSignInAvailable && (
            <div className="field">
              <span className="field-label">Sign-in method</span>
              <Tabs
                value={usesPassword ? "password" : "google"}
                onChange={setGmailMethod}
                options={[
                  { value: "google", label: "Sign in with Google" },
                  { value: "password", label: "App password" },
                ]}
              />
            </div>
          )}

          {usesPassword ? (
            <TextField
              label="Password"
              type="password"
              value={props.pendingPassword}
              placeholder={props.hasSecret ? "•••••••• saved on this computer" : "Enter the password"}
              autoComplete="new-password"
              hint={
                <>
                  {type.passwordHelp && (
                    <>
                      {type.passwordHelp.text}{" "}
                      <button type="button" className="link" onClick={() => openExternal(type.passwordHelp!.url)}>
                        {type.passwordHelp.linkText} <Icon name="external" size={13} />
                      </button>
                      <br />
                    </>
                  )}
                  Saved in a file only your user account on this computer can read, never in the settings file.
                </>
              }
              onChange={props.onPasswordChange}
            />
          ) : (
            <div className="field">
              <span className="field-label">Sign-in</span>
              <div className="sign-in-row">
                {props.hasSecret ? <StatusPill tone="success">Signed in</StatusPill> : <StatusPill tone="neutral">Not signed in yet</StatusPill>}
                <span className="field-hint">
                  You sign in with {type.signInName} in your browser. The sign-in is saved on this computer.
                </span>
              </div>
            </div>
          )}

          <Toggle
            label="Master account"
            description="The copy in this account is kept, and its Duplicates folder receives everything that is moved."
            checked={props.isMaster}
            onChange={(checked) => checked && props.onMakeMaster()}
          />

          <ConnectionTester account={account} hasUnsavedChanges={props.hasUnsavedChanges} usesBrowserSignIn={!usesPassword} />

          <div className="editor-footer">
            <button type="button" className="button danger-quiet" onClick={props.onRemove}>
              <Icon name="trash" /> Remove account
            </button>
          </div>
        </div>
      ) : (
        <div className="editor-body">
          <p className="card-description">Most people never need to change these. Leave a field empty to use the default shown.</p>
          <div className="field-grid">
            <TextField
              label="Server"
              value={providerSettings.host ?? ""}
              placeholder={type.defaultHost || "imap.example.com"}
              monospace
              hint={account.accountType === "imap" ? "Required. Your provider's IMAP server name or IP address." : undefined}
              onChange={(value) => setProviderSetting("host", value.trim() || undefined)}
            />
            <TextField
              label="Port"
              type="number"
              value={providerSettings.port ? String(providerSettings.port) : ""}
              placeholder={String(defaultImapPort)}
              hint="IMAP over TLS."
              onChange={(value) => setProviderSetting("port", value ? Number(value) : undefined)}
            />
          </div>
          {!isGmail && (
          <TextField
            label="User name"
            value={providerSettings.userName ?? ""}
            placeholder={account.emailAddress || "Same as the email address"}
            hint="Leave empty to sign in with the full email address."
            onChange={(value) => setProviderSetting("userName", value.trim() || undefined)}
          />
          )}
          {usesPassword ? (
            <div className="field-grid">
              <TextField
                label="Saved password name"
                value={providerSettings.keychainService ?? ""}
                placeholder={defaultKeychainService}
                monospace
                onChange={(value) => setProviderSetting("keychainService", value.trim() || undefined)}
              />
              <TextField
                label="Password environment variable"
                value={providerSettings.passwordEnvironmentVariable ?? ""}
                placeholder="Not used"
                monospace
                hint="Read the password from this variable instead of the saved one."
                onChange={(value) => setProviderSetting("passwordEnvironmentVariable", value.trim() || undefined)}
              />
            </div>
          ) : account.provider === "outlook" ? (
            <TextField
              label="Sign-in scopes"
              value={providerSettings.scopes ?? ""}
              placeholder={defaultMicrosoftScopes}
              monospace
              onChange={(value) => setProviderSetting("scopes", value.trim() || undefined)}
            />
          ) : null}
          <Field label="Internal name" value={account.name} />
        </div>
      )}
    </div>
  );
}

function Field(props: { label: string; value: string }) {
  return (
    <div className="field">
      <span className="field-label">{props.label}</span>
      <code className="read-only">{props.value}</code>
      <div className="field-hint">Used in the settings file and the move log.</div>
    </div>
  );
}

function ConnectionTester(props: { account: AccountSettings; hasUnsavedChanges: boolean; usesBrowserSignIn: boolean }) {
  const [state, setState] = useState<"idle" | "testing" | "done">("idle");
  const [result, setResult] = useState<ConnectionResult | null>(null);
  const [deviceSignIn, setDeviceSignIn] = useState<BrowserSignIn | null>(null);
  const streamIdentifier = `test-${props.account.name}`;

  useEffect(() => {
    const unlisten = listenToEngine((line) => {
      if (line.stream_identifier !== streamIdentifier) return;
      const signIn = findDeviceSignIn(line.line);
      if (signIn) setDeviceSignIn(signIn);
    });
    return () => {
      unlisten.then((stop) => stop());
    };
  }, [streamIdentifier]);

  const run = async () => {
    setState("testing");
    setResult(null);
    setDeviceSignIn(null);
    try {
      setResult(await testConnection(props.account.name, streamIdentifier));
    } catch (error) {
      setResult({ ok: false, error: String(error) });
    }
    setDeviceSignIn(null);
    setState("done");
  };

  return (
    <div className="connection-tester">
      <div className="connection-row">
        <button type="button" className="button secondary" disabled={state === "testing" || props.hasUnsavedChanges} onClick={run}>
          {state === "testing" ? <span className="spinner" /> : <Icon name="check" />}
          {props.usesBrowserSignIn ? "Sign in and test" : "Test connection"}
        </button>
        {props.hasUnsavedChanges && <span className="field-hint">Save your changes first.</span>}
        {result?.ok && (
          <StatusPill tone="success">
            Connected · {result.folderCount} folders
          </StatusPill>
        )}
      </div>
      {deviceSignIn && <SignInCard signIn={deviceSignIn} waitingText="The test continues once you have signed in." />}
      {result && !result.ok && <div className="notice danger">{result.error}</div>}
    </div>
  );
}
