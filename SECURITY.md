# Security & Privacy Policy

## Reporting a Vulnerability
If you discover a security vulnerability in **CDInteractive — Christmas Dreams**, please report it responsibly via:
* **GitHub Private Security Advisories:** <https://github.com/fjhuerta-67/christmas-dreams/security/advisories/new>
* **Email:** `fjhuerta@gmail.com`

Please include steps to reproduce and the build version/platform. We aim to acknowledge reports within 72 hours and ship a verified fix via public GitHub Actions CI.

## Privacy Policy
See our full **[Privacy Policy](PRIVACY.md)** — in short:
* **Zero Telemetry / Zero Tracking:** Christmas Dreams does **not** collect analytics, crash dumps, hardware identifiers, or personal information.
* **Local Storage Only:** Settings, high scores, unlocked levels, and level ranks are stored exclusively in a local `config.ini` file on your device.
* **Optional User-Initiated Multiplayer Networking:** Single-player gameplay makes **zero** network connections. Network packets (local LAN UDP broadcast on port `27125`, direct peer-to-peer UDP, and optional RFC-5389 STUN lookup to `stun.l.google.com:19302` for displaying your public NAT address) are sent **only** when you explicitly open the in-game **PartyMatch** menu or run `--dedicated`.

## Supply Chain & Code Signing
All official release binaries are compiled transparently from this public repository on GitHub-hosted CI runners (`.github/workflows/ci.yml`). See [docs/CODE_SIGNING_POLICY.md](docs/CODE_SIGNING_POLICY.md) for our Code Signing Policy.
