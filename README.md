# email-cleaner

A C++ command-line tool that scans several Outlook mailboxes, treats one as the master
account, and moves duplicate emails and old verification-code emails into a
`Duplicates` folder in each account, so you can review them and delete them yourself.
The tool never deletes anything.

## What it does

1. Signs in to every account listed in the settings file through Microsoft Graph.
2. Reads every folder except the excluded ones (Sent Items, Drafts, Deleted Items,
   Junk Email, Outbox and the duplicates folder itself, by default).
3. Finds duplicates. Two emails are duplicates when either:
   - they have the same Internet Message-ID (the same email delivered more than once), or
   - they have the same sender, subject and body (ignoring case and whitespace) and arrived
     within `duplicateTimeWindowMinutes` of each other.

   In each group of duplicates the copy in the master account is kept. When no copy is
   in the master account, the oldest copy is kept. All other copies, in any account,
   including the master, are moved.
4. Finds verification-code emails older than `verificationCodeMaximumAgeDays`, by looking
   for the `verificationPhrases` in the subject or body.
5. Prints every message it would move. With `--apply` it moves them to the
   `duplicatesFolderName` folder of the account the message is in, creating the folder
   when needed. Graph cannot move mail between accounts, so each account has its own
   duplicates folder.

## Building

Requires CMake 3.24 or newer, a C++20 compiler and libcurl. nlohmann/json and
GoogleTest are downloaded by CMake.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
```

## One-time setup: register the application with Microsoft

The tool signs in with Microsoft's device code flow, which works for personal accounts
(Outlook.com, Hotmail, Live) and for Microsoft 365 work or school accounts.

1. Go to https://entra.microsoft.com and open **App registrations**, then **New registration**.
2. Name it `email-cleaner`. Under supported account types choose
   **Accounts in any organizational directory and personal Microsoft accounts**.
   Leave the redirect URI empty and register.
3. Copy the **Application (client) ID** into `applicationClientIdentifier` in your settings.
4. Open **Authentication** and set **Allow public client flows** to **Yes**, then save.
5. Open **API permissions** and make sure these delegated Microsoft Graph permissions are
   present: `User.Read`, `Mail.ReadWrite` and `offline_access`.

## Settings

Copy `config/settings.example.json` to `~/.config/email-cleaner/settings.json` and edit it.

| Setting | Meaning |
| --- | --- |
| `applicationClientIdentifier` | Client ID from the app registration. |
| `tenant` | `common` (default) for a mix of personal and work accounts, `consumers` for personal only. |
| `masterAccount` | The `name` of the account whose copies are kept. |
| `accounts` | Each account's `name` (your label) and `emailAddress`. The address is checked after sign-in so mail is never moved in the wrong mailbox. |
| `duplicatesFolderName` | Folder that receives moved mail. Default `Duplicates`. |
| `verificationCodeMaximumAgeDays` | Verification-code emails older than this are moved. Default 7. |
| `duplicateTimeWindowMinutes` | How far apart identical emails without a matching Message-ID may arrive. Default 10. |
| `excludedFolders` | Top-level folders that are not scanned, including their subfolders. |
| `verificationPhrases` | Phrases that mark an email as a verification code. |
| `tokenCacheDirectory` | Where sign-in refresh tokens are stored (owner-only permissions). |

## Running

```bash
./build/email-cleaner            # dry run: report only
./build/email-cleaner --apply    # move the reported messages
```

The first run asks you to sign in to each account by visiting a Microsoft URL and
entering a code. Later runs reuse the cached sign-in. To sign in again, delete that
account's file in the token cache directory.
