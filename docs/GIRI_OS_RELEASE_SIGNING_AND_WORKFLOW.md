# Giri OS Offline Release Signing & Verification Workflow

**Status:** **`DESIGN COMPLETE — PRODUCTION OFFLINE GPG KEY NOT PROVISIONED (RELEASE BLOCKER)`**  
**Last Updated:** 2026-12-30  
**Repository:** `https://github.com/abhinavgiri45/giri-os`

> This document defines the release-signing architecture required **before** any public signed APT/update repository, R2 publication, or public Beta ISO release. Do **not** generate a production private signing key inside this Git repository, inside a test VM, inside the ISO image, or inside an ordinary GitHub Actions build runner. Never paste private key material into chat or issue trackers.

---

## 1. Key Hierarchy & Offline Private-Key Custody

| Key Role | Type / Parameters | Storage Location | Lifetime | Usage |
| :--- | :--- | :--- | :--- | :--- |
| **Offline Root Identity Key (Master Key)** | Ed25519 (`certify` only, `[C]`), passphrase-protected | Air-gapped offline device (or hardware token/smartcard), never online | 5 years (review annually) | Certify/revoke signing subkeys only; never signs day-to-day packages |
| **Repository Metadata Signing Subkey** | Ed25519 (`sign` only, `[S]`), passphrase-protected | Air-gapped offline signing host (or YubiKey/OpenPGP card) | 1 year (rotate before expiry) | Signs APT `InRelease` / `Release.gpg`, Giri `manifest.json.sig`, and `SHA256SUMS.asc` |
| **ISO Release Signing Subkey (Optional Separation)** | Ed25519 (`sign` only, `[S]`), passphrase-protected | Same offline custody boundary (separate subkey for blast-radius isolation) | 1 year | Signs Beta/GA `.iso` checksum manifests |

### Mandatory Custody Rules
1. **Air-gapped generation:** Generate the master key and subkeys on a trusted offline machine (or live read-only Linux USB disconnected from networks) with full disk/media encryption and strong passphrase entropy.
2. **Encrypted offline backups:** Store two independent encrypted backups (e.g., encrypted USB drives in separate physical locations) plus the pre-generated **revocation certificate** (stored separately from the passphrase).
3. **Zero-secret repository/CI rule:** Private keys must **never** exist in Git, `.env`, `.env.example`, GitHub Actions artifacts, the ISO, or any installed Giri OS image.
4. **Public-key distribution only:** Only the ASCII-armored **public key** (`giri-archive-keyring.asc`) and binary keyring (`giri-archive-keyring.gpg`) are committed/shipped in Giri OS (`/usr/share/keyrings/`).

## 2. Key Identity & Fingerprint Verification

Before embedding any public key into Giri OS or shipping a signed release:
1. Record the **full 40-hex-character OpenPGP v4/v5 fingerprint** (never short 32-bit key IDs).
2. Publish the fingerprint across independent channels:
   - Official repository (`docs/GIRI_OS_RELEASE_SIGNING_AND_WORKFLOW.md` + `giri-archive-keyring.asc` committed on protected `main`).
   - Official website (`https://giri-os.pages.dev`).
   - Release notes / GitHub Release body (signed by GitHub commit verification once configured).
3. Verify the public key in CI and on installed clients using `gpgv` (NOT full `gpg` with mutable web-of-trust):
   ```sh
   gpgv --keyring /usr/share/keyrings/giri-archive-keyring.gpg manifest.json.sig manifest.json
   ```
   *(Already validated using a disposable test Ed25519 key in `M1.10-R2`: `GOOD=0`, `TAMPERED=1`; production key test remains pending.)*

## 3. Repository Metadata, Package & ISO Verification

- **APT repositories:** Use signed `InRelease` (and detached `Release.gpg`) with SHA-256/SHA-512 digests referencing every `Packages`/`Packages.gz`/`.deb`. Never enable `trusted=yes` or `Trusted: yes`; Giri Updater explicitly rejects unsigned or downgraded repositories.
- **Giri Updater manifests (`IUpdateStorageBackend` / R2 / Pages):**
  1. Upload immutable release artifacts first (`pool/*.deb`, `.iso`, deltas).
  2. Verify SHA-256 digests and exact file sizes on every artifact (never trust S3/R2 `ETag` as a SHA-256).
  3. Transfer the manifest + `SHA256SUMS` to the **offline signing station**; sign detached signatures (`manifest.json.sig`, `SHA256SUMS.asc`).
  4. Verify signatures locally with `gpgv` before uploading metadata and flipping the channel pointer (`stable.json` / `beta.json`).
  5. Clients enforce: valid signature from pinned keyring, non-expired `expires_at`, monotonic version/serial anti-downgrade check, and exact SHA-256 match before unpacking or running `apt`/`dpkg`.
- **ISO artifacts:** Publish `.iso`, `SHA256SUMS`, and `SHA256SUMS.asc` together so users can verify both integrity and authenticity before flashing USB media.

## 4. Key Rotation & Revocation Policy

- **Planned rotation (60 days before subkey expiry):**
  1. Generate a new signing subkey `[S]` using the offline master key.
  2. Ship the updated `giri-archive-keyring` package signed by the **outgoing** subkey (dual-key transition window of >= 90 days).
  3. Switch signing to the new subkey once clients have refreshed.
  4. Let the old subkey expire cleanly (do not revoke prematurely unless compromised).
- **Emergency revocation (suspected compromise):**
  1. Publish the pre-generated revocation certificate immediately on GitHub, website, and update mirrors.
  2. Issue an emergency `giri-archive-keyring` update removing the compromised key fingerprint and pause affected update channels (`/etc/giri-update/paused` or channel freeze) until clients transition.
  3. Rotate repository credentials independently of GPG keys.

## 5. CI Separation: Untrusted Build vs Authorized Signing

```text
[GitHub Actions / Build Host] (UNTRUSTED with signing keys)
  - Builds native binaries, .deb packages, ISO, SBOM, SHA256SUMS
  - Runs unit tests, sanitizers, ShellCheck, CVE scan, boot smoke tests
  - Uploads unsigned build artifacts + build-provenance manifest
                │
                ▼  (Manual download & digest check by owner/guardian)
[Offline Signing Station] (AIR-GAPPED)
  - Verifies artifact SHA-256 matches CI summary / reproducible build
  - Signs SHA256SUMS.asc, manifest.json.sig, InRelease with [S] subkey
  - Appends entry to offline signing audit log
                │
                ▼  (Detached signatures only — zero private key leaves station)
[Release Publication] (Owner-Approved Environment / Static Hosting)
  - Verifies gpgv --keyring giri-archive-keyring.gpg
  - Uploads immutable artifacts first, signed metadata second, channel pointer last
```

## 6. Signing Audit Records

Maintain an append-only release-signing log (stored in Git without private material) recording for every signed release:
- Release ID & channel (`private-rc` / `beta` / `stable`).
- Exact Git commit SHA on canonical `main`.
- Artifact filenames, exact byte sizes, and SHA-256 digests.
- Signing subkey full 40-hex fingerprint and UTC signing timestamp.
- Verifier command output (`gpgv` Good signature confirmation).
- Expiration timestamp of signed metadata.

## 7. Current Operational Status

| Control | Status |
| :--- | :--- |
| Detached signature verification (`gpgv 2.2.40`) | `UNIT-TESTED` (disposable test key: `GOOD=0`, `TAMPERED=1`) |
| `tools/giri-r2-publish.sh` signature & SHA-256 gates | `UNIT-TESTED` (mock/negative tests; `jq` required on publisher host) |
| Production offline master key & signing subkeys | **`BLOCKED — NOT PROVISIONED`** (requires owner/guardian offline setup) |
| Public keyring (`giri-archive-keyring.asc`) in ISO | **`BLOCKED — NOT PROVISIONED`** |
| End-to-end signed live release verification | **`BLOCKED`** |
