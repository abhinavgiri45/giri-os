# Giri OS — Release Signing Implementation & Offline Workflow

**Date:** 2026-12-30  
**Branch / Base:** `main` (`318496047bedf049954ae2383d77b582b75463e6` + **uncommitted** local release-engineering changes)  
**Companion Design Reference:** [`docs/GIRI_OS_RELEASE_SIGNING_AND_WORKFLOW.md`](docs/GIRI_OS_RELEASE_SIGNING_AND_WORKFLOW.md)  
**Production Key Status:** **`BLOCKED — OFFLINE PRODUCTION GPG KEY NOT PROVISIONED`**

> No production private signing key has been generated anywhere (not in Git, CI, Backblaze B2, GitHub Releases, `.env`, ISOs, VMs, or chat). Owner approval and air-gapped setup are required before generating a production key.

---

## 1. Source Implementation Added

| File | Purpose | Evidence Level |
| :--- | :--- | :--- |
| `native/cpp/giri-shell-core/include/girishell/ReleaseSecurity.hpp` | Public C++20 verification-only API (`ReleaseMetadata`, `ReleaseVerifyPolicy`, `ReleaseVerifyResult`, `ReleaseVerifyError`, `ReleaseSecurity`) | Static source inspection (Debian 12 GCC 12 CI pending owner-approved commit/push) |
| `native/cpp/giri-shell-core/src/ReleaseSecurity.cpp` | Implements strict 40-hex OpenPGP fingerprint validation, fail-closed UTC ISO-8601 expiry checks, channel normalization (`stable`/`beta`/`preview`, legacy `nightly` → `preview`), monotonic `release_serial` anti-downgrade guard, `gpgv --status-fd 1` `VALIDSIG` pinned-key verification, non-symlink/size/SHA-256 artifact checks, and full bundle verification | Static source inspection (header/delimiter audit passed; GCC 12 `-Werror` CI pending) |
| `tools/giri-sign-release.sh` | Offline-station-only POSIX signing helper (refuses `CI=true`/`GITHUB_ACTIONS=true`, refuses `GNUPGHOME` inside a Git working tree, enforces 40-hex fingerprint, generates `SHA256SUMS`, signs detached `manifest.json.asc` + `SHA256SUMS.asc`, verifies with `gpgv`, prints/appends public audit JSON line) | Static source inspection (`#!/bin/sh`, LF-only; `shellcheck` wired into `native-build-test.yml`) |
| `native/tests/test_giri_dual_storage.cpp` | GTest cases for channel separation, fingerprint pinning, expiry, downgrade rejection, and disposable Ed25519 keygen sign/verify/tamper tests (`gpg`+`gpgv` gated with `GTEST_SKIP()` when absent) | Static source inspection (`gpgv`+`gnupg` installed in updated `native-build-test.yml` & `build-iso.yml`) |

## 2. Security Controls Enforced

1. **Zero private keys in repo/CI/client:** Clients run verification-only `gpgv --status-fd 1 --keyring <public-keyring>`.
2. **Pinned full 40-hex OpenPGP fingerprints:** Short 32-bit/64-bit key IDs are rejected (`isValidFingerprint40`). Even a valid signature from another key present in the same keyring fails closed with `UNTRUSTED_KEY_FINGERPRINT`.
3. **Fail-closed metadata expiry:** Missing, malformed, or expired `expires_at_utc` returns `EXPIRED_METADATA` (`allowExpiredForTesting` defaults to `false`).
4. **Channel separation:** Metadata signed for `beta` or `preview` is rejected when `expectedChannel` is `stable` (`CHANNEL_MISMATCH`).
5. **Downgrade protection:** `release_serial` must be positive and `>= minAcceptedSerial` (`DOWNGRADE_REJECTED`).
6. **Tampered artifact & manifest rejection:** Exact byte size, SHA-256, non-symlink `lstat`, and safe relative path checks reject any modified artifact (`HASH_MISMATCH`, `SIZE_MISMATCH`, `MISSING_OR_SYMLINK`, `UNSAFE_PATH`) or modified manifest (`INVALID_SIGNATURE`).
7. **CI/signing separation:** `tools/giri-sign-release.sh` exits `70` if `GITHUB_ACTIONS=true` or `CI=true`, and exits `77` if `GNUPGHOME` sits inside a Git working tree.

## 3. Disposable Test-Key Validation vs Production Key Status

| Check | Test Key Result | Production Key Status |
| :--- | :--- | :--- |
| Earlier `gpgv 2.2.40` detached verification (`M1.10-R2`) | Historical VM/unit test: `GOOD=0`, `TAMPERED=1` | **Not provisioned** |
| New `ReleaseSecurityTest.DisposableEd25519KeyVerificationAndTamperRejection` | Authored (`test_giri_dual_storage.cpp`); **not yet executed** (no local `gpg`/`gpgv`/`g++` on Windows host; Debian 12 CI pending commit/push) | **Not provisioned** |
| Offline production master key (`[C]`) & signing subkey (`[S]`) | N/A | **Owner approval & air-gapped setup required** |
| Public keyring (`giri-archive-keyring.asc`) embedded in ISO | N/A | **Blocked on production key** |

## 4. Key Rotation & Revocation Summary

- **Planned rotation (60 days pre-expiry):** Add new `[S]` subkey offline, ship dual-key `giri-archive-keyring` signed by outgoing subkey (`>= 90` days overlap), switch signing, let old subkey expire.
- **Emergency revocation:** Publish pre-generated revocation certificate on GitHub and `https://giri-os.pages.dev`, pause update channels (`/etc/giri-update/paused`), rotate keyring package, and rotate storage API keys independently.

## 5. Required Owner Action

Approve air-gapped generation of the Giri OS production master/signing key pair outside Antigravity/CI/VM, then provide **only** the exported public keyring (`giri-archive-keyring.asc`) and full 40-hex fingerprint. Never share private key material.
