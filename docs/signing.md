# Signing the installers

Unsigned apps make Mac and Windows warn people before they open them ("Apple could not verify…",
"Windows protected your PC"). The CI build signs the installers when the repository secrets below
are present. Until then it builds them unsigned and shows a warning on the run, so nothing breaks
while the accounts are being set up.

Secrets live only in GitHub (Settings > Secrets and variables > Actions). Never commit a
certificate, key or password. The `gh secret set` commands below run on your Mac from the
repository folder; each one either reads the value from a file or prompts for it.

## Mac: Developer ID signing and notarization

Cost: Apple Developer Program, $99 a year.

1. Enroll as an individual at https://developer.apple.com/programs/enroll/ with your Apple ID.
   Approval usually takes a day or two.
2. Create the certificate. In Xcode, open Settings > Accounts, select your team, click
   Manage Certificates, then + > **Developer ID Application**.
3. Export it. In Keychain Access > login > My Certificates, right-click
   "Developer ID Application: …", choose Export, save as `DeveloperID.p12` and pick a password.
4. Find the signing identity name:
   `security find-identity -v -p codesigning` shows
   `Developer ID Application: Your Name (TEAMID)`.
5. Create an API key for notarization. In https://appstoreconnect.apple.com go to
   Users and Access > Integrations > App Store Connect API > Team Keys, click +, give it
   **Developer** access and download `AuthKey_XXXXXXXXXX.p8` (it can be downloaded only once).
   Note the Key ID and the Issuer ID shown on that page.
6. Add the secrets:

   ```sh
   base64 -i DeveloperID.p12 | gh secret set APPLE_CERTIFICATE
   gh secret set APPLE_CERTIFICATE_PASSWORD            # the export password from step 3
   gh secret set APPLE_SIGNING_IDENTITY --body "Developer ID Application: Your Name (TEAMID)"
   gh secret set APPLE_API_KEY_ID --body "XXXXXXXXXX"
   gh secret set APPLE_API_ISSUER --body "00000000-0000-0000-0000-000000000000"
   gh secret set APPLE_API_PRIVATE_KEY < AuthKey_XXXXXXXXXX.p8
   ```

   Then delete `DeveloperID.p12` and the `.p8` file, or keep them somewhere safe off the repo.

With all six, the Mac job signs the app and the engine inside it, sends the app to Apple to be
notarized, and staples the result, so the disk image opens with no warning. With only the first
three it signs but doesn't notarize (Mac still warns), and the run says so.

## Windows: Azure Artifact Signing

Cost: about $10 a month (Basic plan, 5,000 signatures). It's the cheapest real option for a
person: a traditional code-signing certificate costs $200–$500 a year and needs a USB token or a
cloud HSM. Artifact Signing (formerly Trusted Signing) is open to individual developers in the
US and Canada.

1. Create an Azure account at https://azure.microsoft.com with a **pay-as-you-go** subscription
   (the free trial isn't accepted). The billing account must be type Individual, with your legal
   name and address exactly as on your driver's license or passport.
2. In the Azure portal, search for **Artifact Signing accounts**, click Create, choose a region
   near you (East US is fine) and the Basic plan. The account's overview page shows its
   **Account URI**, such as `https://eus.codesigning.azure.net/`.
3. In the account, open Access control (IAM) and give yourself the
   **Artifact Signing Identity Verifier** role.
4. Open Identity validations > New identity > Public > Individual, and finish the check in
   Microsoft Authenticator (a photo of your ID and a face check). It can take from minutes to a
   few days.
5. Once it says Completed, open Certificate profiles > Create > **Public Trust**, pick the
   identity, and name the profile (for example `email-cleaner`).
6. Create the login CI uses. In Microsoft Entra ID > App registrations > New registration, name
   it `email-cleaner-ci`. Note its Application (client) ID and Directory (tenant) ID. Under
   Certificates & secrets, add a client secret and copy its Value.
7. Back in the Artifact Signing account's Access control (IAM), give `email-cleaner-ci` the
   **Artifact Signing Certificate Profile Signer** role (older screens say "Trusted Signing"
   instead of "Artifact Signing" in role names).
8. Add the secrets:

   ```sh
   gh secret set AZURE_TENANT_ID --body "directory (tenant) id"
   gh secret set AZURE_CLIENT_ID --body "application (client) id"
   gh secret set AZURE_CLIENT_SECRET                   # paste the client secret value
   gh secret set AZURE_SIGNING_ENDPOINT --body "https://eus.codesigning.azure.net/"
   gh secret set AZURE_SIGNING_ACCOUNT --body "your artifact signing account name"
   gh secret set AZURE_SIGNING_PROFILE --body "email-cleaner"
   ```

The Windows job then signs the app, the engine and both installers (.exe and .msi). Windows
SmartScreen may still show "Windows protected your PC" for the first few weeks of downloads. That
fades as the signed files build reputation; it is not a sign that signing failed. The client
secret expires (24 months at most), so set a reminder to renew it.

## Linux

Linux doesn't warn about unsigned `.deb`, `.rpm` or AppImage files the way Mac and Windows do, so
signing them wouldn't change what people see. Signing matters only if Email Cleaner is later
published in an apt or dnf repository, which uses a free GPG key.

## Checking a build

Each job has a "Check the signature(s)" step that prints who signed each file. If the secrets are
set but a file comes out unsigned (or the Mac app fails Gatekeeper after notarization), the step
fails the build instead of shipping an unsigned installer.
