// The settings file, as the C++ engine reads it. Fields the app does not know are kept as they are.

export type AccountType = "outlook" | "icloud" | "imap";

export interface ProviderSettings {
  host?: string;
  port?: number;
  userName?: string;
  keychainService?: string;
  passwordEnvironmentVariable?: string;
  scopes?: string;
  [key: string]: unknown;
}

export interface AccountSettings {
  name: string;
  emailAddress: string;
  provider: "outlook" | "imap";
  // Used only by this app, to show the right fields and defaults.
  accountType?: AccountType;
  providerSettings?: ProviderSettings;
  [key: string]: unknown;
}

export interface GeminiSettings {
  enabled: boolean;
  model: string;
  apiKeyEnvironmentVariable: string;
  maximumCharactersPerMessage: number;
}

export interface Settings {
  masterAccount: string;
  accounts: AccountSettings[];
  duplicatesFolderName: string;
  excludedFolders: string[];
  verificationCodeMaximumAgeDays: number;
  verificationPhrases: string[];
  gemini: GeminiSettings;
  microsoft: { applicationClientIdentifier: string; tenant: string };
  moveLogPath: string;
  [key: string]: unknown;
}

export interface AccountTypeDescription {
  label: string;
  description: string;
  provider: "outlook" | "imap";
  defaultHost: string;
  usesPassword: boolean;
}

export const accountTypes: Record<AccountType, AccountTypeDescription> = {
  outlook: {
    label: "Outlook or Microsoft 365",
    description: "Outlook.com, Hotmail, Live, work and school. Sign in with Microsoft.",
    provider: "outlook",
    defaultHost: "outlook.office365.com",
    usesPassword: false,
  },
  icloud: {
    label: "iCloud",
    description: "iCloud Mail, with an app-specific password.",
    provider: "imap",
    defaultHost: "imap.mail.me.com",
    usesPassword: true,
  },
  imap: {
    label: "Other (IMAP)",
    description: "Any provider that supports IMAP.",
    provider: "imap",
    defaultHost: "",
    usesPassword: true,
  },
};

export const defaultExcludedFolders = ["\\Trash", "\\Junk", "Deleted Items", "Junk Email"];

export const defaultVerificationPhrases = [
  "verification code",
  "verify your",
  "one-time passcode",
  "one-time password",
  "one time code",
  "security code",
  "sign-in code",
  "login code",
  "confirmation code",
  "authentication code",
  "your code is",
];

export const defaultImapPort = 993;
export const defaultKeychainService = "email-cleaner";
export const defaultMicrosoftScopes = "https://outlook.office.com/IMAP.AccessAsUser.All offline_access";

export function createDefaultSettings(): Settings {
  return {
    masterAccount: "",
    accounts: [],
    duplicatesFolderName: "Duplicates",
    excludedFolders: [...defaultExcludedFolders],
    verificationCodeMaximumAgeDays: 7,
    verificationPhrases: [...defaultVerificationPhrases],
    gemini: {
      enabled: false,
      model: "gemini-flash-latest",
      apiKeyEnvironmentVariable: "GEMINI_API_KEY",
      maximumCharactersPerMessage: 4000,
    },
    microsoft: { applicationClientIdentifier: "", tenant: "common" },
    moveLogPath: "~/.config/email-cleaner/move-log.jsonl",
  };
}

// Fills in anything missing from a settings file written by hand or by an older version.
export function normalizeSettings(raw: Partial<Settings>): Settings {
  const defaults = createDefaultSettings();
  const settings: Settings = {
    ...defaults,
    ...raw,
    gemini: { ...defaults.gemini, ...(raw.gemini ?? {}) },
    microsoft: { ...defaults.microsoft, ...(raw.microsoft ?? {}) },
    accounts: (raw.accounts ?? []).map((account) => ({ ...account })),
  };
  // The engine always adds the duplicates folder itself, so it is not shown in the list.
  settings.excludedFolders = settings.excludedFolders.filter((folder) => folder !== settings.duplicatesFolderName);
  for (const account of settings.accounts) {
    account.provider = account.provider ?? "outlook";
    account.accountType = account.accountType ?? guessAccountType(account);
  }
  return settings;
}

export function guessAccountType(account: AccountSettings): AccountType {
  if (account.provider !== "imap") {
    return "outlook";
  }
  return account.providerSettings?.host === accountTypes.icloud.defaultHost ? "icloud" : "imap";
}

export function accountServer(account: AccountSettings): string {
  return account.providerSettings?.host || accountTypes[account.accountType ?? "outlook"].defaultHost;
}

// Short identifier made from an email address, used as the account's name in the settings file.
export function makeAccountName(emailAddress: string, existingNames: string[]): string {
  const base =
    emailAddress
      .toLowerCase()
      .replace(/@.*/, "")
      .replace(/[^a-z0-9]+/g, "-")
      .replace(/^-|-$/g, "") || "account";
  let candidate = base;
  let counter = 2;
  while (existingNames.includes(candidate)) {
    candidate = `${base}-${counter++}`;
  }
  return candidate;
}

// Problems that stop the settings from being saved, keyed by where they are shown.
export function findSettingsProblems(settings: Settings): string[] {
  const problems: string[] = [];
  if (settings.accounts.length === 0) {
    problems.push("Add at least one account.");
  }
  for (const account of settings.accounts) {
    const label = account.emailAddress || "An account";
    if (!/^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(account.emailAddress)) {
      problems.push(`${label}: enter a valid email address.`);
    }
    if (account.provider === "imap" && !account.providerSettings?.host) {
      problems.push(`${label}: enter the mail server on the Advanced tab.`);
    }
  }
  if (settings.accounts.length > 0 && !settings.accounts.some((account) => account.name === settings.masterAccount)) {
    problems.push("Choose a master account.");
  }
  if (
    settings.accounts.some((account) => account.provider === "outlook") &&
    !settings.microsoft.applicationClientIdentifier.trim()
  ) {
    problems.push("Outlook accounts need the Microsoft application ID (Accounts, Microsoft sign-in).");
  }
  if (!/^[\x20-\x7e]+$/.test(settings.duplicatesFolderName)) {
    problems.push("The duplicates folder name must use plain letters, numbers and punctuation.");
  }
  return problems;
}

// The JSON written to disk: app-only fields are kept, empty advanced overrides are dropped.
export function serializeSettings(settings: Settings): string {
  const copy: Settings = JSON.parse(JSON.stringify(settings));
  for (const account of copy.accounts) {
    const providerSettings = account.providerSettings ?? {};
    for (const key of Object.keys(providerSettings)) {
      const value = providerSettings[key];
      if (value === "" || value === undefined || value === null) {
        delete providerSettings[key];
      }
    }
    account.providerSettings = providerSettings;
  }
  return JSON.stringify(copy, null, 2) + "\n";
}
