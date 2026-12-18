# Code Signing Policy — CDInteractive Christmas Dreams

This document describes the code signing policy for **CDInteractive — Christmas Dreams** (<https://github.com/fjhuerta-67/christmas-dreams>), released as free open-source software under the **[Apache License 2.0](../LICENSE)** (OSI-approved, no proprietary components, no commercial dual-licensing).

> **Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).**  
> Signed Windows release executables display **SignPath Foundation** as the verified Authenticode certificate publisher.

## 1. Scope of Signed Artifacts
Only official release binaries compiled directly from this public repository on **GitHub-hosted CI runners** via [`.github/workflows/ci.yml`](../.github/workflows/ci.yml) are submitted for signing:
* **Windows x64:** `ChristmasDreams.exe` (Authenticode SHA-256 + RFC-3161 timestamp, built on `windows-latest` with zero bundled third-party DLLs or executables).
* **Android `arm64-v8a`:** `ChristmasDreams-android-arm64.apk` (APK Signature Scheme v2/v3 via persistent release keystore stored exclusively in encrypted GitHub Secrets).
* **macOS Apple Silicon:** `ChristmasDreams.app` (built on `macos-15`).

Binaries built on personal or developer workstations are **never** submitted for release signing.

## 2. Team Roles & Security Controls
* **Maintainer / Committer / Reviewer / Approver:** Javier Huerta (`@fjhuerta-67`, `fjhuerta@gmail.com`).
* **Multi-Factor Authentication (MFA):** Strictly enforced on all privileged GitHub and SignPath accounts.
* **Build Provenance:** Signing runs exclusively from the `main` branch on GitHub-hosted runners (`windows-latest`, `ubuntu-latest`, `macos-15`). Workflow re-runs are not used to bypass review.
* **Manual Signing Approval:** Release signing requests submitted to SignPath require explicit maintainer approval before certificate signing completes.
* **Hardware Security Module (HSM) Key Protection:** Project maintainers never possess or access the private code-signing key; it is generated and stored exclusively inside SignPath's Hardware Security Module (HSM). No private keys, `.pfx`, or `.jks` files are ever committed to source control.

## 3. Privacy & Malware-Free Commitment
* Christmas Dreams contains **no** malware, adware, PUPs, telemetry, or trackers.
* Full privacy practices (zero telemetry, local `config.ini` only, optional user-initiated UDP/STUN PartyMatch) are published in our **[Privacy Policy](../PRIVACY.md)** and **[Security Policy](../SECURITY.md)**.
