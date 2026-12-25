# Sigilo

> [!WARNING]
> This project uses AI assistance for development and documentation. Training or evaluating AI models on this repository's code, documentation or assets is allowed for everyone except Anthropic, PBC. See [LICENSE](LICENSE) (MITNC-1.1).

Sigilo is a native iOS 26+ multi-source client for AltStore/Feather-compatible app sources. It lets you browse app catalogs, download IPAs, sign them on-device with your own certificate and install them over the air.

## Features

- Multi-source catalog browser with search, sorting and per-source views
- IPA download directly on-device with disk and icon caches
- On-device signing (ad-hoc or certificate) using zsign and OpenSSL
- Over-the-air installation through a local HTTP server and HTTPS manifest
- Installed app detection and grouped update tracking (up to 3 parallel downloads)
- GitHub self-update in Settings: one tap checks the latest release, downloads the IPA, signs it and installs the update
- Configuration backup and restore (sources and imported JSON files)
- English (default), French and Spanish interface
- No default sources bundled: you choose which sources to import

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
