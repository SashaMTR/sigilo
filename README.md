> [!WARNING]
> This project uses AI assistance for development and documentation. Training or evaluating AI models on this repository's code, documentation or assets is allowed for everyone except Anthropic, PBC. See [LICENSE](LICENSE) (MITNC-1.1).

# Sigilo

A native iOS 26+ multi-source client for AltStore and Feather-compatible app sources. Browse app catalogs, download IPAs, sign them on-device with your own certificate and install them over the air.

<p align="center">
  <img src="assets/screenshots/hero.webp" alt="Sigilo's sources list, an app page and the updates list, side by side">
</p>
<table>
<tr>
<td align="center" width="33%"><img src="assets/screenshots/search.webp" alt="Searching for Delta in the sources list"><br><b>Search</b><br><sub>Every source at once</sub></td>
<td align="center" width="33%"><img src="assets/screenshots/files.webp" alt="Imported and signed IPA files"><br><b>Files</b><br><sub>Imported and signed IPAs</sub></td>
<td align="center" width="33%"><img src="assets/screenshots/settings.webp" alt="Certificates, backup and app update settings"><br><b>Settings</b><br><sub>Certificates, backup, self-update</sub></td>
</tr>
</table>

- **Sources:** AltStore and Feather-compatible catalogs, with search, sorting and per-source views. No default sources are bundled: you choose which ones to import.
- **On-device signing:** zsign with OpenSSL, using your own certificate and provisioning profile, or ad-hoc signing where iOS allows it. Unchanged files are reused from the source IPA without recompression.
- **Over-the-air install:** a local HTTP server and HTTPS manifest install the signed IPA straight to your iPhone.
- **Updates:** installed apps are detected automatically; tracked apps show available updates, with grouped updates and up to 3 parallel downloads.
- **Self-update:** Settings → Update Sigilo checks the latest GitHub release, downloads the IPA, signs it with your imported certificate and installs it.
- **Files:** import IPAs and tweaks, keep signed IPAs, and re-sign or install them later.
- **Backup:** export and restore your preferences, tracked apps and imported sources.
- **Languages:** English (default), French and Spanish.

## Requirements

- iOS 26.0 or later (arm64 only, MinimumOSVersion 26.0)
- An Apple developer certificate and provisioning profile (.p12 + .mobileprovision) for certificate signing
- An IPA signer such as Feather, KSign or AltStore to re-sign the release IPA on your device

## Install

Download the latest IPA (`Sigilo-vX.Y.ipa`) from the [latest release](https://github.com/SashaMTR/sigilo/releases/latest) and import it into Feather, KSign or AltStore to re-sign it with your certificate. You can also install it with any signing tool you usually use.

After the first install, updates can be installed directly from Sigilo: Settings → Update Sigilo. The app checks the latest GitHub release and installs it with your imported certificate.

## Build from source

Building is done on Linux and produces an arm64 iOS 26+ IPA.

Prerequisites:

- clang and clang++ with a target supporting arm64-apple-ios26.0
- An iPhoneOS SDK (default: ~/.local/share/sigilo-sdk/repo/iPhoneOS16.5.sdk, override with SIGILO_SDK)
- An OpenSSL.framework for iOS (override with OPENSSL_FW)
- zsign sources (override with ZSIGN_SRC) or a prebuilt build/zsign/libzsign.a
- Optional actool (override with SIGILO_ACTOOL) for the asset catalog and dark icon

Build:

    tools/build_ios.sh

The IPA is written to build/sigilo.ipa.

## Project layout

- ios/ - iOS app: Objective-C UI (main.m), OTA HTTP server, p12 check, Info.plist
- src/ - portable C core: source decoding, JSON parsing, search index, zip helpers and network cache
- tools/ - build scripts, zsign build and icon generator
- tests/ - host tests for the core and network layers
- makefile - host builds and tests

## AI notice

This project uses AI assistance for development and documentation. Everyone except Anthropic, PBC is allowed to use, modify, redistribute and train AI models on this repository's code, documentation and assets. Anthropic, PBC and parties acting for it are excluded from the license; see [LICENSE](LICENSE).

## License

[LICENSE](LICENSE) - MIT + No Capture License (MITNC-1.1), source-available, grants MIT-style rights to everyone except Anthropic, PBC.
