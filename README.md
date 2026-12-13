# email-cleaner

A C++ command-line tool that scans several mailboxes, treats one as the master account, and
moves duplicate emails and old verification-code emails into a `Duplicates` folder in the
master account, so you can review them and delete them yourself. The tool never deletes
anything, and every move is logged so it can be undone.

## How it works

1. Connects to every account in the settings file. Accounts are reached through **providers**,
   one per vendor or platform: `outlook` (Outlook.com and Microsoft 365 over IMAP with Microsoft
   sign-in), which is what Outlook for Mac shows, `gmail` (Gmail and Google Workspace with Sign in
   with Google), and `imap` (any other IMAP server, such as iCloud, with a password saved in the
   secrets file).
   Gmail's All Mail, Starred and Important views are never scanned, and a message with several
   Gmail labels counts once. Other vendors and platforms are added as new providers without changing the rest of the program
   (see `include/email_cleaner/mail_provider.hpp` and `source/provider_factory.cpp`).
2. Reads every folder, including Sent and Drafts, except the ones in `excludedFolders`
   (Deleted Items and Junk by default). The duplicates folder and each account's deleted-items
   folder are always skipped.
3. Finds duplicates by **body only**, ignoring sender, subject and date:
   - Bodies with the same checksum (SHA-256 of the readable text, ignoring spacing and capitals)
     are duplicates, with no further checks.
   - Bodies that look alike (sharing at least half their three-word phrases) are scored. With Gemini
     off, word by word: the words that line up in the same order divided by the longer body's word
     count, ignoring case, punctuation and links. With Gemini on, Gemini returns the percentage
     (it sees only the bodies, no headers).
   - A score at or above `matchThreshold` (default 90) is a duplicate. 100 means identical only.
   - With Gemini on, `gemini.smartMatchLevel` (empty by default) saves requests: look-alike pairs
     are compared word by word first, scores at or above the threshold match right away, scores
     below the level do not match, and only scores in between are sent to Gemini.
4. In each group of duplicates the copy in the master account is kept. When no copy is in the
   master account, the oldest copy is kept.
5. Finds verification-code emails older than `verificationCodeMaximumAgeDays`. An email must
   contain one of the `verificationPhrases`; when Gemini is enabled, Gemini must also agree that
   it is a verification code.
6. Moves everything it found into `duplicatesFolderName` in the master account:
   - A message already in the master account is moved there.
   - A message in another account is copied into the master's duplicates folder (keeping its
     read state and received date), and the original is moved to that account's Deleted Items,
     because a mail server cannot move a message between accounts.
7. Writes every move to the move log (`moveLogPath`), with the account, folder and message it
   came from.

## Rules

Outlook-style rules live at the bottom of **Cleaning rules** (and in `rules` in the settings file).
Each rule has a name, an on/off switch, the accounts it applies to (all by default), conditions that
must all match, an action, and "stop checking other rules".

- Conditions: sender (address or name) contains, To or Cc contains, subject contains, body
  contains (comma-separated values match any of them, ignoring capitals), older than N days, has
  attachments, and flagged or starred.
- Actions, always within the email's own account and logged for Move back: **Move** to a folder,
  **Delete** (moves to Deleted Items; nothing is permanently deleted), **Archive** (the Archive
  folder, or All Mail in Gmail) and **Mark as junk** (the Junk folder).
- Rules are checked top to bottom in the same pass as duplicates, and win over them. Matches show
  in Preview with Ignore (ignoring a rule match stops that rule for that email only), are carried
  out by Move or Clean, and can be moved back.
- **Test** counts how many emails from the last four weeks a saved rule matches, changing nothing
  (`email-cleaner test-rule --rule NAME [--weeks N]`).

## Batches and the background service

The settings app runs cleaning through a background service (`email-cleaner serve`) that keeps
going after the app closes. A run works back from today one calendar period at a time
(`batchWindow`: `day`, `week` or `month`, Monday-to-Sunday weeks, default `week`), scanning all
accounts for the same period, so it shows results right away. Duplicates are only matched within
a period. Results reach the app `resultsPerPage` at a time (default 20) and the lists page through
them while the run continues.

- **Clean** moves what it finds as it goes. Each finished period is recorded in
  `processed-ranges.json`, and later runs skip it. The period that contains today is checked on
  every run. A period with a failed move is checked again next time.
- **Preview** lists what it finds without moving it. **Move** moves everything found so far, and
  those periods count as cleaned.
- **Ignore**, under each result in a preview, leaves that match out of Move and records it in
  `ignored-matches.json` (by account and Message-ID), so those emails are never treated as
  duplicates again and an ignored verification code is never moved. Unticking it undoes that.
- **Check mail from** (on the Clean page) limits a Preview or Clean to today (since midnight), the
  last 7 days (today and the six days before) or the last month (since the same date last month);
  **All** goes back to the oldest mail. A week only partly covered by the limit is not recorded as
  cleaned, so a later full run still checks the rest of it.
- **Pause** stops after the current period; the next run continues from there.
- **Start over** forgets which periods were cleaned.

The service listens on `service.sock` in Email Cleaner's folder (one JSON request per line: `start`,
`pause`, `move`, `status`, `results`, `startOver`, `shutdown`), logs to `service.log` in the same
folder, and stops by itself after 30 idle minutes. The app starts it when needed, as a separate
process that is not tied to the app's window, on the Mac, Linux and Windows alike (Windows 10
version 1803 or later, which added the local sockets it uses). Nothing is added to login items or
scheduled tasks.

Email Cleaner's folder is `~/.config/email-cleaner` on a Mac and on Linux, and
`%APPDATA%\Email Cleaner` on Windows. In the settings file, paths starting with
`~/.config/email-cleaner` mean that folder on every system, so one settings file works on all of them.

## Previewing before moving

`email-cleaner preview` finds everything a clean would move, without moving anything, and prints
each group of duplicates (the accounts involved, the first lines of the body, and the sender and
subject of every copy, marking the one that is kept) and the old verification codes. The list is
saved next to the move log, and `email-cleaner clean --from-preview` moves exactly that list
without scanning again. In the settings app, the Clean page has a **Preview** button and a
**Move** button under the results.

## Moving emails back

The settings app's **Move back** page lists every moved email that is still in Duplicates (newest
first, searchable), with a checkbox for each and **Select all** at the top. **Move back** puts the
chosen ones back in the account and folder they came from. From the command line:

```bash
./build/email-cleaner list-moves                      # JSON list with record identifiers
printf '%s\n' RECORD_ID ... | ./build/email-cleaner restore --selected
```

## Undoing a run

Each run prints a run identifier. To put that run's messages back where they came from:

```bash
./build/email-cleaner restore --run 2026-12-10T20:30:00Z
```

Without `--run`, every logged move that has not been restored yet is put back. A message is only
restored if it is still where the tool left it; anything you already deleted is skipped and
reported. For a message that came from another account, the original is moved back out of that
account's Deleted Items and the copy in the master is moved to the master's Deleted Items.

## Secrets

Passwords, sign-in tokens and API keys are kept in `secrets.json` in Email Cleaner's folder, never
in the settings file. Only your user account can read or write it (on a Mac, permissions 600 in a
folder with permissions 700, and the same on Linux; on Windows, the file and folder grant access to your account alone,
with permissions inherited from elsewhere removed), the same approach command-line tools such as
`gh` use, so Email Cleaner never asks for your password after setup. Anyone who can log in as you, or read your backups,
could read it. Versions before this one used the macOS Keychain; their secrets are moved into the
file the first time the app opens (macOS asks to allow access one last time) and then removed
from the Keychain.

## Settings app

`app/` holds a Mac, Windows and Linux app for everything in the settings file: accounts (with the technical details
on each account's Advanced tab), cleaning rules, smart matching, and a Clean page that runs the
engine, shows its progress, and lists past runs with an Undo button. It is a React front end in a
Tauri shell; the C++ engine does all the mail and secrets work.

```bash
cd app
npm install
npm run prepare-engine     # copies build/email-cleaner into the app bundle
npx tauri dev              # run it during development
npx tauri build --bundles app   # build "Email Cleaner.app"
```

Building the app needs Node.js and Rust (`brew install node rust`). `npm run dev` alone opens the
front end in a browser with sample data, which is handy for design work.

The app's **Help** page (in the sidebar) explains every feature for everyday users, with a picture
of each screen. The pictures in `app/src/help` are taken from that browser version with made-up
accounts and emails, so no real address appears in them. After changing a screen, take them again
with `node scripts/capture-help-screenshots.mjs` from `app/` (needs Node.js 22 and Google Chrome).

### Windows installer

Every push and pull request runs the **Build** workflow (`.github/workflows/build.yml`) on GitHub,
which builds and tests the engine on Windows, on a Mac and on Linux and attaches the installers to the run:
`email-cleaner-windows` holds `Email Cleaner_<version>_x64-setup.exe` (recommended: it installs for
the current user without asking for administrator rights) and an `.msi` for managed installs, and
`email-cleaner-mac` holds the disk image. Open the run under **Actions** and download them from
**Artifacts**. The installers are signed (Mac: Developer ID and notarized; Windows: Azure Artifact
Signing) once the signing secrets in [docs/signing.md](docs/signing.md) are added. Until then they
are unsigned: Windows SmartScreen shows "Windows protected your PC" the first time (choose
**More info**, then **Run anyway**), and the Mac asks you to allow the app in System Settings >
Privacy & Security. The workflow fails
unless the repository secrets `EMAIL_CLEANER_GOOGLE_CLIENT_ID` and `EMAIL_CLEANER_GOOGLE_CLIENT_SECRET`
hold the Google client (the same values as `local.cmake`), so every installer has Sign in with Google.

`scripts/fetch-installers.sh` downloads them to your Mac without opening GitHub: it waits for the
build of the commit you have checked out (push it first) and puts the installers in
`~/Downloads/Email Cleaner installers/` (`windows/`, `mac/`, `linux/`, and `build.txt` naming the
commit),
replacing the previous ones, so a Windows or Linux virtual machine that shares your home folder can
install from there. `scripts/build-app.sh` runs it at the end of every Mac build; set
`EMAIL_CLEANER_SKIP_INSTALLERS=1` to skip it. It needs the GitHub CLI (`brew install gh`, then
`gh auth login`).

To build on a Windows computer instead, install Visual Studio 2022 (Desktop development with C++),
CMake, Git, Node.js, Rust and [vcpkg](https://github.com/microsoft/vcpkg), set `VCPKG_ROOT` to
the vcpkg folder, and run `scripts\build-app.ps1` in PowerShell. The installers end up in
`app\src-tauri\target\release\bundle`.

### Linux packages

The same **Build** workflow builds the Linux app for x86_64 (most PCs) and ARM (aarch64, such as
an Ubuntu ARM virtual machine on an Apple Silicon Mac), then installs and starts each package on
Debian 12 and 13, Ubuntu 22.04 and 24.04 and Fedora 41 before the run passes. `email-cleaner-linux-x86_64` and
`email-cleaner-linux-aarch64` each hold:

- `email-cleaner_amd64.deb` or `email-cleaner_arm64.deb`, for Debian, Ubuntu and their relatives
  (Linux Mint, Pop!_OS ...): `sudo apt install ./email-cleaner_amd64.deb`, or double-click it.
- `email-cleaner.x86_64.rpm` or `email-cleaner.aarch64.rpm`, for Fedora:
  `sudo dnf install ./email-cleaner.x86_64.rpm`.
- `Email-Cleaner-x86_64.AppImage` or `Email-Cleaner-aarch64.AppImage`, for any other desktop Linux
  (openSUSE, Arch ...), with no install: make it executable (`chmod +x`, or Properties >
  Permissions) and double-click it.

The packages add Email Cleaner to the applications menu (under Office). They need a desktop, so
they do not run on server systems such as Alpine or Amazon Linux. RHEL, AlmaLinux and Rocky 9 are
not supported either: they lack the WebKitGTK 4.1 web view the app's window is drawn with, and
their system libraries are older than the AppImage's. Google sign-in opens the
default browser, as on the Mac and Windows.

To build them yourself on a Mac or Linux computer with Docker, run
`packaging/linux/build-in-container.sh` in a Debian 12 container (it builds for the computer's own
processor; see the comment at its top). The packages end up in `dist/`.
`packaging/linux/test-package.sh` is the install-and-start test the workflow runs.

To build directly on Debian or Ubuntu instead, install `build-essential cmake libcurl4-openssl-dev
libssl-dev libwebkit2gtk-4.1-dev libayatana-appindicator3-dev librsvg2-dev libxdo-dev`, Node.js and
Rust, and run `scripts/build-app.sh`.

## Building

Requires CMake 3.24 or newer, a C++20 compiler, libcurl, OpenSSL 3 and iconv. On Windows, vcpkg
supplies the libraries listed in `vcpkg.json` (see `scripts\build-app.ps1`). On Debian or Ubuntu,
`sudo apt install build-essential cmake libcurl4-openssl-dev libssl-dev`. On a Mac:

```bash
brew install cmake openssl@3
```

nlohmann/json and GoogleTest are downloaded by CMake.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
```

## One-time setup

### Register the application with Microsoft

Outlook accounts sign in with Microsoft's device code flow, which works for personal accounts
(Outlook.com, Hotmail, Live) and for Microsoft 365 work or school accounts.

1. Go to https://entra.microsoft.com, open **App registrations**, then **New registration**.
2. Name it `email-cleaner`. Under supported account types choose
   **Accounts in any organizational directory and personal Microsoft accounts**.
   Leave the redirect URI empty and register.
3. Copy the **Application (client) ID** into `microsoft.applicationClientIdentifier`.
4. Open **Authentication** and set **Allow public client flows** to **Yes**, then save.
5. Open **API permissions**, choose **Add a permission**, **APIs my organization uses**,
   **Office 365 Exchange Online**, **Delegated permissions**, and add `IMAP.AccessAsUser.All`.

The first run asks you to sign in to each account by visiting a Microsoft page and entering a
code. The refresh token is saved in the secrets file (see [Secrets](#secrets)), so later runs
reuse the sign-in.

### Gmail

Gmail accounts always use **Sign in with Google**: the user clicks **Sign in and test**, picks
their account on Google's page in the browser and allows access. Nothing has to be set up in
Google by the user. The refresh token is saved in the secrets file. App passwords are not
offered: the app moves Gmail accounts set up with one by older versions to Sign in with Google,
and the engine refuses an `imap` account on `imap.gmail.com`. Every build has the Google client
built in (CI fails without it).

### Building in the Google client (developer, once)

"Sign in with Google" uses one OAuth client that the developer registers and builds into the
program. The client ID and secret are read at build time from `local.cmake` (ignored by git; see
`local.cmake.example`) or from the environment variables `EMAIL_CLEANER_GOOGLE_CLIENT_ID` and
`EMAIL_CLEANER_GOOGLE_CLIENT_SECRET`. They are never committed. To register the client:

1. In https://console.cloud.google.com, select the project, open **APIs & Services**, **Library**,
   and enable **Gmail API**.
2. In **Google Auth Platform**: **Branding** (app name, support email, developer contact),
   **Audience** (user type **External**), **Data Access** (add the scope `https://mail.google.com/`).
3. **Clients**, **Create client**, type **Desktop app**. Put the client ID and secret in `local.cmake`
   and rebuild the engine and the app.

`https://mail.google.com/` is a restricted scope. While the app is in **Testing**, only the test
users listed on the **Audience** page (up to 100) can sign in, and their sign-in lasts 7 days. A
public release needs Google's OAuth verification, including a yearly third-party security assessment
(CASA) for restricted scopes.

### Gemini

Create an API key at https://aistudio.google.com/apikey and put it in the environment, not in
the settings file:

```bash
export GEMINI_API_KEY=your-key
```

Set `gemini.enabled` to `false` to use exact content matching and the phrase list only.
When Gemini is enabled, it receives look-alike bodies (up to `maximumCharactersPerMessage`
characters each, no headers) for duplicate checks, and for verification-code checks the sender
address, subject, date and body of old emails that contain a code phrase.

## Settings

Copy `config/settings.example.json` to `~/.config/email-cleaner/settings.json` and edit it.

| Setting | Meaning |
| --- | --- |
| `masterAccount` | The `name` of the account whose copies are kept and that holds the duplicates folder. |
| `accounts` | Each account's `name` (your label), `emailAddress`, `provider` and `providerSettings`. See [Account login details](#account-login-details). |
| `duplicatesFolderName` | Folder in the master account that receives moved mail. Default `Cleanup`. An existing folder inside another (`Cleanup/Duplicates`) works too; a new name is created at the top level. The app can list the master account's folders to choose from. |
| `duplicatesInMasterAccount` | `true` (default): everything goes to the duplicates folder in the master account. `false`: each account moves its duplicates to the duplicates folder in that same account, with no copying between accounts. |
| `protectFlaggedEmails` | `true` (default): flagged (Outlook) or starred (Gmail) emails are never moved as duplicates or old verification codes. Rules still apply to them. |
| `protectedSenders` | Senders whose email is never cleaned (no duplicates, codes or rules): an address, or a domain such as `work.com` that also covers its subdomains. |
| `excludedFolders` | Folders that are not scanned, by name, path (`Archive/2019`), or special use (`\Trash`, `\Junk`, `\Sent`, `\Drafts`, `\All`). A top-level name also excludes its subfolders. |
| `verificationCodeMaximumAgeDays` | Verification-code emails older than this are moved. Default 7. |
| `verificationPhrases` | Phrases that mark an email as a possible verification code. |
| `gemini` | `enabled`, `model`, `apiKeyEnvironmentVariable` and `maximumCharactersPerMessage`. |
| `microsoft` | `applicationClientIdentifier` from the app registration and `tenant` (`common`). |
| `moveLogPath` | The move log used by `restore`. |

## Account login details

Every account needs enough detail to log in to its IMAP server. Passwords and tokens are never
written in the settings file.

**Outlook.com and Microsoft 365** (`"provider": "outlook"`): the server defaults to
`outlook.office365.com` port 993 and the user name to `emailAddress`. Sign-in uses Microsoft's
browser sign-in, and the refresh token is saved in the secrets file.

```json
{ "name": "primary", "emailAddress": "you@outlook.com", "provider": "outlook" }
```

**Any other IMAP server** (`"provider": "imap"`), such as iCloud or a mail host that uses an
app-specific password:

```json
{
  "name": "icloud",
  "emailAddress": "you@icloud.com",
  "provider": "imap",
  "providerSettings": { "host": "imap.mail.me.com", "port": 993, "userName": "you@icloud.com" }
}
```

The password is saved in the secrets file (see [Secrets](#secrets)) under the account's internal
`name`, so editing the email address or user name keeps it. The settings app saves it for you. Without the app, save it with:

```bash
read -s PASSWORD && printf '%s\n' "$PASSWORD" | ./build/email-cleaner set-secret --account icloud
```

To read it from an environment variable instead, set `"passwordEnvironmentVariable": "ICLOUD_PASSWORD"`
in `providerSettings`. `keychainService` changes the name the password is filed under.

| providerSettings | Meaning |
| --- | --- |
| `host` | IMAP server (required for `imap`). |
| `port` | IMAP over TLS port. Default 993. |
| `userName` | Login name. Default `emailAddress`. |
| `keychainService` | Name the password is filed under in the secrets file (`imap` only). Default `email-cleaner`. |
| `passwordEnvironmentVariable` | Read the password from this environment variable instead (`imap` only). |
| `scopes` | OAuth scopes (`outlook` only). |

## Running

```bash
./build/email-cleaner                       # clean, using ~/.config/email-cleaner/settings.json
./build/email-cleaner --settings my.json    # clean with another settings file
./build/email-cleaner restore --run ID      # undo one run
```
