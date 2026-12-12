// The settings file, as the C++ engine reads it. Fields the app does not know are kept as they are.

export type AccountType = "outlook" | "gmail" | "icloud" | "imap";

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
  provider: "outlook" | "gmail" | "imap";
  // Used only by this app, to show the right fields and defaults.
  accountType?: AccountType;
  providerSettings?: ProviderSettings;
  [key: string]: unknown;
}

export interface GeminiSettings {
  enabled: boolean;
  // Empty (null) sends every look-alike pair to Gemini; a percentage sends only word-by-word
  // scores between it and the match threshold.
  smartMatchLevel?: number | null;
  model: string;
  apiKeyEnvironmentVariable: string;
  maximumCharactersPerMessage: number;
}

export type RuleConditionField = "sender" | "recipient" | "subject" | "body" | "olderThanDays" | "hasAttachments" | "flagged";

export interface RuleCondition {
  field: RuleConditionField;
  value: string;
}

export interface MailRule {
  name: string;
  enabled: boolean;
  accounts: string[];
  conditions: RuleCondition[];
  action: "move" | "delete" | "archive" | "junk";
  folder: string;
  stopProcessing: boolean;
}

export const ruleConditionFields: { value: RuleConditionField; label: string; placeholder: string }[] = [
  { value: "sender", label: "Sender contains", placeholder: "news@shop.com, Shop Deals" },
  { value: "recipient", label: "To or Cc contains", placeholder: "you@example.com" },
  { value: "subject", label: "Subject contains", placeholder: "sale, offer" },
  { value: "body", label: "Body contains", placeholder: "unsubscribe" },
  { value: "olderThanDays", label: "Older than (days)", placeholder: "30" },
  { value: "hasAttachments", label: "Has attachments", placeholder: "" },
  { value: "flagged", label: "Flagged or starred", placeholder: "" },
];

export const ruleActions: { value: MailRule["action"]; label: string }[] = [
  { value: "move", label: "Move to folder" },
  { value: "delete", label: "Delete (to Deleted Items)" },
  { value: "archive", label: "Archive" },
  { value: "junk", label: "Mark as junk" },
];

export function createRule(existingNames: string[]): MailRule {
  let name = "New rule";
  let counter = 2;
  while (existingNames.includes(name)) name = `New rule ${counter++}`;
  return { name, enabled: true, accounts: [], conditions: [{ field: "sender", value: "" }], action: "archive", folder: "", stopProcessing: true };
}

export interface Settings {
  masterAccount: string;
  accounts: AccountSettings[];
  duplicatesFolderName: string;
  duplicatesInMasterAccount: boolean;
  excludedFolders: string[];
  protectedSenders: string[];
  protectFlaggedEmails: boolean;
  verificationCodeMaximumAgeDays: number;
  verificationPhrases: string[];
  gemini: GeminiSettings;
  microsoft: { applicationClientIdentifier: string; tenant: string };
  google: { applicationClientIdentifier: string };
  moveLogPath: string;
  batchWindow: "day" | "week" | "month";
  resultsPerPage: number;
  matchThreshold: number;
  rules: MailRule[];
  [key: string]: unknown;
}

export interface AccountTypeDescription {
  label: string;
  description: string;
  provider: "outlook" | "gmail" | "imap";
  // Shown for accounts that sign in through the browser instead of a password.
  signInName?: string;
  defaultHost: string;
  usesPassword: boolean;
  // Where to create the password this provider accepts over IMAP, when it is not the normal one.
  passwordHelp?: { text: string; url: string; linkText: string };
}

export const accountTypes: Record<AccountType, AccountTypeDescription> = {
  outlook: {
    label: "Outlook or Microsoft 365",
    description: "Outlook.com, Hotmail, Live, work and school. Sign in with Microsoft.",
    provider: "outlook",
    signInName: "Microsoft",
    defaultHost: "outlook.office365.com",
    usesPassword: false,
  },
  gmail: {
    label: "Gmail",
    description: "Gmail and Google Workspace. Sign in with Google.",
    provider: "gmail",
    signInName: "Google",
    defaultHost: "imap.gmail.com",
    usesPassword: false,
  },
  icloud: {
    label: "iCloud",
    description: "iCloud Mail, with an app-specific password.",
    provider: "imap",
    defaultHost: "imap.mail.me.com",
    usesPassword: true,
    passwordHelp: {
      text: "iCloud needs an app-specific password, not your Apple Account password.",
      url: "https://account.apple.com/account/manage",
      linkText: "Create one at account.apple.com",
    },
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
    duplicatesFolderName: "Cleanup",
    duplicatesInMasterAccount: true,
    excludedFolders: [...defaultExcludedFolders],
    protectedSenders: [],
    protectFlaggedEmails: true,
    verificationCodeMaximumAgeDays: 7,
    verificationPhrases: [...defaultVerificationPhrases],
    gemini: {
      enabled: false,
      model: "gemini-flash-latest",
      apiKeyEnvironmentVariable: "GEMINI_API_KEY",
      maximumCharactersPerMessage: 4000,
    },
    microsoft: { applicationClientIdentifier: "", tenant: "common" },
    google: { applicationClientIdentifier: "" },
    moveLogPath: "~/.config/email-cleaner/move-log.jsonl",
    batchWindow: "week",
    resultsPerPage: 20,
    matchThreshold: 90,
    rules: [],
  };
}

// Fills in anything missing from a settings file written by hand or by an older version.
// With migrate, accounts set up by an older version are moved to their current form (for example
// Gmail with a password becomes Gmail with Google sign-in); the change still has to be saved.
export function normalizeSettings(raw: Partial<Settings>, migrate = true): Settings {
  const defaults = createDefaultSettings();
  const settings: Settings = {
    ...defaults,
    ...raw,
    gemini: { ...defaults.gemini, ...(raw.gemini ?? {}) },
    microsoft: { ...defaults.microsoft, ...(raw.microsoft ?? {}) },
    google: { ...defaults.google, ...(raw.google ?? {}) },
    accounts: (raw.accounts ?? []).map((account) => ({ ...account })),
    rules: (raw.rules ?? []).map((rule) => ({ ...createRule([]), ...rule, conditions: (rule.conditions ?? []).map((condition) => ({ ...condition, value: String(condition.value) })) })),
  };
  // The engine always adds the duplicates folder itself, so it is not shown in the list.
  settings.excludedFolders = settings.excludedFolders.filter((folder) => folder !== settings.duplicatesFolderName);
  for (const account of settings.accounts) {
    account.provider = account.provider ?? "outlook";
    // "Other" accounts pointed at Gmail or iCloud are shown as those types.
    if (!account.accountType || account.accountType === "imap") {
      account.accountType = guessAccountType(account);
    }
    // Gmail always uses Sign in with Google with the full address; app passwords are not offered.
    if (migrate && account.accountType === "gmail") {
      account.provider = "gmail";
      if (account.providerSettings?.userName) {
        const { userName: _userName, ...rest } = account.providerSettings;
        account.providerSettings = rest;
      }
    }
  }
  return settings;
}

export function guessAccountType(account: AccountSettings): AccountType {
  if (account.provider === "outlook") return "outlook";
  if (account.provider === "gmail") return "gmail";
  const host = account.providerSettings?.host ?? "";
  for (const type of ["gmail", "icloud"] as const) {
    if (host === accountTypes[type].defaultHost) return type;
  }
  return "imap";
}

const accountTypeByDomain: Record<string, AccountType> = {
  "gmail.com": "gmail",
  "googlemail.com": "gmail",
  "icloud.com": "icloud",
  "me.com": "icloud",
  "mac.com": "icloud",
  "outlook.com": "outlook",
  "hotmail.com": "outlook",
  "live.com": "outlook",
  "msn.com": "outlook",
};

// The account type an email address most likely needs, when its domain is a well-known one.
export function detectAccountType(emailAddress: string): AccountType | null {
  const domain = emailAddress.toLowerCase().split("@")[1] ?? "";
  return accountTypeByDomain[domain] ?? null;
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
// Whether an account signs in with a password (rather than in the browser).
export function accountUsesPassword(account: AccountSettings): boolean {
  return account.provider === "imap";
}

export function findSettingsProblems(settings: Settings, googleSignInAvailable = true): string[] {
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

  if (settings.accounts.some((account) => account.provider === "imap" && account.providerSettings?.host?.trim().toLowerCase() === "imap.gmail.com")) {
    problems.push("Gmail accounts use Sign in with Google. Choose Gmail as the account type.");
  }
  if (!googleSignInAvailable && settings.accounts.some((account) => account.provider === "gmail")) {
    problems.push("This copy of Email Cleaner was built without Sign in with Google. Install the latest Email Cleaner to sign in to Gmail.");
  }
  const ruleNames = new Set<string>();
  for (const rule of settings.rules) {
    const label = `Rule "${rule.name || "(no name)"}"`;
    if (!rule.name.trim()) problems.push("Every rule needs a name.");
    else if (ruleNames.has(rule.name)) problems.push(`${label}: another rule has the same name.`);
    ruleNames.add(rule.name);
    if (rule.conditions.length === 0 || rule.conditions.some((condition) => condition.value.trim() === "")) {
      problems.push(`${label}: fill in every condition (a rule needs at least one).`);
    }
    if (rule.action === "move" && !rule.folder.trim()) problems.push(`${label}: choose the folder to move to.`);
  }
  const smartLevel = settings.gemini.smartMatchLevel;
  if (settings.gemini.enabled && smartLevel != null && (smartLevel < 1 || smartLevel >= settings.matchThreshold)) {
    problems.push(`The smart match level must be below the match threshold (${settings.matchThreshold}%), or empty.`);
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
    // A user name equal to the email address is the default, so it is not written.
    if (typeof providerSettings.userName === "string" && providerSettings.userName.toLowerCase() === account.emailAddress.toLowerCase()) {
      delete providerSettings.userName;
    }
    account.providerSettings = providerSettings;
  }
  return JSON.stringify(copy, null, 2) + "\n";
}

// Names of accounts whose sign-in settings normalizeSettings would change.
export function findMigratedAccounts(raw: Partial<Settings>): string[] {
  const before = normalizeSettings(raw, false);
  const after = normalizeSettings(raw, true);
  const signInSettings = (account: AccountSettings | undefined) =>
    JSON.stringify([account?.provider, account?.providerSettings?.host ?? null, account?.providerSettings?.userName ?? null]);
  return after.accounts
    .filter((account, index) => signInSettings(account) !== signInSettings(before.accounts[index]))
    .map((account) => account.name);
}
