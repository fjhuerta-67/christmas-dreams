# Code Signing Policy — CDInteractive Christmas Dreams

This document describes the code signing policy for **CDInteractive — Christmas Dreams** (<https://github.com/fjhuerta-67/christmas-dreams>), licensed under the **Apache License 2.0** (OSI-approved, no proprietary components, no commercial dual-licensing).

> *Free code signing on Windows is intended to be provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).*

## 1. Scope of Signed Artifacts
Only official release binaries compiled directly from this public repository on **GitHub-hosted CI runners** via [`.github/workflows/ci.yml`](../.github/workflows/ci.yml) are eligible for signing:
* **Windows x64:** `ChristmasDreams.exe` (Authenticode SHA-256 + RFC-3161 timestamp, built on `windows-latest`)
* **Android `arm64-v8a`:** `ChristmasDreams-android-arm64.apk` (APK Signature Scheme v2/v3 via persistent release keystore stored exclusively in encrypted GitHub Secrets)
* **macOS Apple Silicon:** `ChristmasDreams.app` (built on `macos-15`)

Binaries built on personal or developer workstations are **never** submitted for release signing.

## 2. Team Roles & Security Controls
* **Maintainer / Committer / Approver:** Javier Huerta (`@fjhuerta-67`, `fjhuerta@gmail.com`)
* **Multi-Factor Authentication (MFA):** Enforced on all GitHub maintainer and SignPath accounts.
* **Branch & Build Provenance:** Release signing runs exclusively from the `main` branch on GitHub-hosted runners (`windows-latest`, `ubuntu-latest`, `macos-15`). Re-runs of stale workflows are not used to bypass code review.
* **Human Approval:** Release signing requests submitted to SignPath require explicit maintainer approval prior to certificate issuance.
* **Zero Private Keys in Source Control:** No private keys, `.pfx`, or `.jks` keystores are ever committed to Git.

## 3. Privacy & Malware-Free Commitment
* Christmas Dreams contains **no** telemetry, adware, trackers, obfuscators, or closed-source third-party binaries.
* Single-player mode performs zero network activity. Optional LAN/Internet multiplayer (UDP + RFC-5389 STUN) activates only when explicitly started by the player in the **PartyMatch** menu or via `--dedicated`.
* Full privacy and vulnerability disclosure details are published in [`SECURITY.md`](../SECURITY.md).
