# Code Signing Guide — CDInteractive Christmas Dreams

Unsigned Windows `.exe` downloads frequently trigger **Microsoft Defender Machine Learning (`!ml`)** and **Windows SmartScreen** warnings even when compiled cleanly from public source code.

`ChristmasDreams.exe` is already hardened against false positives:
* Standard `WinMain` entry point (no custom `/ENTRY:` override)
* Full MSVC exploit mitigations (`/GS`, `/guard:cf`, `/DYNAMICBASE`, `/NXCOMPAT`, `/HIGHENTROPYVA`, `/CETCOMPAT`)
* Genuine Win32 `.rsrc` section (`VS_VERSION_INFO`, UAC `asInvoker` + Per-Monitor V2 DPI manifest, and festive `.ico` icon)
* Zero `GetAsyncKeyState` polling (pure focused-window `WM_KEYDOWN`/`WM_KEYUP`), zero dynamic XInput/DPI `GetProcAddress`

To eliminate **all** SmartScreen / Defender warnings permanently for public freeware distribution, sign releases using one of the options below.

---

## Option 1 (Recommended — Free for Open Source): SignPath Foundation
[SignPath Foundation](https://signpath.org/) provides **free Authenticode code signing** for open-source projects via GitHub Actions:
1. Ensure this repository has an OSI-approved open-source license (`MIT` or `Apache-2.0`) and a brief privacy/security policy.
2. Apply at <https://signpath.org/projects/> (typical approval: ~1 week).
3. Once approved, add the official `signpath/github-action-submit-signing-request` step to `.github/workflows/ci.yml` after `windows-m1-build`.

## Option 2 (Fastest Individual/Commercial — ~$10/mo): Microsoft Azure Artifact Signing
Microsoft's **Azure Artifact Signing** (formerly *Azure Trusted Signing*) grants **instant SmartScreen reputation** (no waiting for download counts):
1. Create an Azure Artifact Signing account + identity validation (individual or org) in the Azure Portal.
2. Add the official `azure/artifact-signing-action@v1` step to `.github/workflows/ci.yml` using GitHub OIDC.

## Option 3 (Already Wired in CI — Bring Your Own `.pfx` Certificate)
`.github/workflows/ci.yml` **already checks for two GitHub Repository Secrets** on every push to `main`:
1. Base64-encode your `.pfx` Authenticode certificate:
   ```powershell
   [Convert]::ToBase64String([IO.File]::ReadAllBytes("cdi_codesign.pfx")) | Set-Clipboard
   ```
2. In GitHub → **Settings → Secrets and variables → Actions**, add:
   * `WIN_SIGN_PFX_BASE64` — the Base64 string of your `.pfx`
   * `WIN_SIGN_PFX_PASSWORD` — the `.pfx` export password
3. Push to `main` — CI automatically runs `signtool.exe sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256` and verifies the signature with `signtool.exe verify /pa`.

---

## Clearing a Defender False Positive Immediately (Free, 24–48h)
If an unsigned preview build ever triggers a Defender `!ml` alert:
1. Download `ChristmasDreams.exe` from [Releases (`latest`)](https://github.com/fjhuerta-67/christmas-dreams/releases/latest).
2. Submit it at **<https://www.microsoft.com/en-us/wdsi/filesubmission>** → select **Software developer** → **Incorrectly detected as malware/malicious**.
3. Microsoft analysts verify and whitelist the hash globally across Defender definitions (usually within 24–48 hours).
