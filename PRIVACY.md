# Privacy Policy — CDInteractive Christmas Dreams

**Effective Date:** December 18, 2026  
**Project:** CDInteractive — Christmas Dreams (<https://github.com/fjhuerta-67/christmas-dreams>)  
**Maintainer / Contact:** Javier Huerta (`fjhuerta@gmail.com`)

**CDInteractive — Christmas Dreams** is free, open-source software released under the [Apache License 2.0](LICENSE). Your privacy is respected completely: **this application does not collect, sell, or transmit personal data.**

---

## 1. Telemetry, Analytics & Tracking
* **None.** Christmas Dreams contains **no** telemetry, usage analytics, advertising SDKs, fingerprinting, or automated crash reporting.
* No accounts, logins, or personal information are required to download or play.

## 2. Network Requests & Multiplayer Activity
* **Zero Background Traffic:** During single-player play, Christmas Dreams performs **zero** network connections and makes **no** background update checks or "phone-home" requests.
* **Optional User-Initiated PartyMatch Multiplayer:** Network packets are sent **only** when you explicitly open the in-game **PartyMatch** menu (`Esc → 4. PartyMatch Setup`) or start the headless server (`--dedicated`):
  * **LAN Discovery:** Broadcasts local UDP discovery beacons on port `27125` within your local network.
  * **STUN NAT Discovery:** Sends a standard RFC-5389 STUN binding request to `stun.l.google.com:19302` solely to determine and display your temporary public `IP:PORT` so friends can connect over the Internet. No persistent user identifier is sent or stored by CDInteractive.
  * **Direct Peer-to-Peer / Dedicated UDP:** Sends gameplay state (positions, inputs, scores, and player display tag) directly to the host/peers you choose to connect to.

## 3. Local Data Storage
Christmas Dreams stores only a small, plain-text local configuration file (`config.ini`) containing your graphics, audio, keybind, difficulty, high score, unlocked level, and rank tally preferences:
* **Windows:** `config.ini` in the application directory
* **macOS:** `~/Library/Application Support/ChristmasDreams/config.ini`
* **Linux / Steam Deck:** `~/.config/ChristmasDreams/config.ini`
* **Android:** App-private internal storage (`config.ini`)

You can inspect or delete `config.ini` at any time. No data is synced to cloud servers.

## 4. Third-Party Services & Code Signing
* Source code and release downloads are hosted on **GitHub** (governed by [GitHub's Privacy Statement](https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement)).
* Free Windows code signing is provided by **SignPath.io** with certificates issued by the **SignPath Foundation** (see our [Code Signing Policy](docs/CODE_SIGNING_POLICY.md) and [SignPath Foundation's Privacy Policy](https://signpath.org/privacy)).

## 5. Contact
Questions or privacy requests can be sent to **Javier Huerta** at `fjhuerta@gmail.com` or opened via [GitHub Issues](https://github.com/fjhuerta-67/christmas-dreams/issues).
