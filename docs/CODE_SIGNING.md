# Code Signing Setup Guide — CDInteractive Christmas Dreams

All official builds are already wired in [`.github/workflows/ci.yml`](../.github/workflows/ci.yml) for **SignPath Foundation (Windows)**, **BYO Authenticode `.pfx` (Windows)**, and **Persistent Android Release Keystore (`.apk`)**.

---

## 1. Windows — Free Open-Source Signing via SignPath Foundation (Recommended!)
This repository now satisfies every SignPath Foundation eligibility requirement:
* Public GitHub repository under an OSI-approved license ([`LICENSE`](../LICENSE) — **Apache License 2.0**)
* Published [`SECURITY.md`](../SECURITY.md) (privacy & vulnerability policy) and [`docs/CODE_SIGNING_POLICY.md`](CODE_SIGNING_POLICY.md)
* 100% transparent builds exclusively on GitHub-hosted runners (`windows-latest`)

### How to Activate (5 minutes once approved):
1. Apply for free OSS code signing at **<https://signpath.org/open-source>** (link `https://github.com/fjhuerta-67/christmas-dreams` and `docs/CODE_SIGNING_POLICY.md`).
2. Install the **SignPath GitHub App** on `fjhuerta-67/christmas-dreams` and create:
   * Project slug: `christmas-dreams`
   * Signing policy slug: `release-signing` (artifact configuration matching `ChristmasDreams.exe`)
3. In GitHub → **Settings → Secrets and variables → Actions**:
   * **Secret:** `SIGNPATH_API_TOKEN` = your SignPath CI user API token
   * **Variable:** `SIGNPATH_ORGANIZATION_ID` = your SignPath Organization UUID
4. Push to `main` — CI automatically uploads the unsigned artifact, submits the signing request via `signpath/github-action-submit-signing-request@v3`, and publishes the **SignPath-signed `ChristmasDreams.exe`** to `releases/latest`!

*(Alternative BYO `.pfx` / Azure Artifact Signing: set secrets `WIN_SIGN_PFX_BASE64` + `WIN_SIGN_PFX_PASSWORD` and CI signs directly with `signtool.exe`.)*

---

## 2. Android — Persistent Release Keystore (In-Place APK Upgrades)
Without a persistent keystore, Android blocks updating an installed APK over an older build because the ephemeral CI key changes every run.

Generate a **25-year release keystore** once (offline, NEVER commit it to Git!) and upload it to GitHub Secrets:

```bash
# 1. Generate persistent release keystore in /tmp (adjust passwords!)
keytool -genkeypair -v \
  -keystore /tmp/christmasdreams-release.jks \
  -alias christmasdreams \
  -keyalg RSA -keysize 2048 -validity 10000 \
  -storepass 'YOUR_STRONG_STORE_PASS' \
  -keypass 'YOUR_STRONG_KEY_PASS' \
  -dname "CN=Javier Huerta,OU=CDInteractive,O=CDInteractive"

# 2. Save to GitHub Actions Secrets (encrypted)
base64 -w 0 /tmp/christmasdreams-release.jks | gh secret set ANDROID_KEYSTORE_BASE64 --repo fjhuerta-67/christmas-dreams
gh secret set ANDROID_KEYSTORE_PASS --repo fjhuerta-67/christmas-dreams --body 'YOUR_STRONG_STORE_PASS'
gh secret set ANDROID_KEY_ALIAS     --repo fjhuerta-67/christmas-dreams --body 'christmasdreams'
gh secret set ANDROID_KEY_PASS      --repo fjhuerta-67/christmas-dreams --body 'YOUR_STRONG_KEY_PASS'

# 3. Back up /tmp/christmasdreams-release.jks to your password manager, then delete /tmp copy!
```

Once those 4 secrets exist, `android-apk-build` automatically signs every `ChristmasDreams-android-arm64.apk` with your persistent release key!

---

## 3. Clearing Unsigned Defender False Positives Immediately (Free, 24–48h)
While waiting for SignPath approval, submit any unsigned `ChristmasDreams.exe` once at **<https://www.microsoft.com/en-us/wdsi/filesubmission>** (*Software developer* → *Incorrectly detected as malware*).
