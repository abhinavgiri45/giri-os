# Giri OS — Dual Private Release Distribution Architecture (Backblaze B2 PRIMARY + Private GitHub SECONDARY)

**Date:** 2026-12-30  
**Branch / Base:** `main` (`318496047bedf049954ae2383d77b582b75463e6` + **uncommitted** local changes)  
**PRIMARY Backend:** **`backblaze-b2`** (private bucket `giri-os-releases`, `us-west-004`, `https://s3.us-west-004.backblazeb2.com`, SSE-B2 `AES256`, Object Lock **disabled**)  
**SECONDARY Emergency Fallback:** **`github-releases`** via separate private repository **`abhinavgiri45/giri-os-private-releases`** (NOT public `abhinavgiri45/giri-os`!)  
**Dedicated GitHub App:** **`Giri OS Private Release Publisher`** (short-lived installation access tokens only)  
**Legacy Inactive Backend:** `cloudflare-r2-s3` (preserved untouched; **not** activated)

> Giri Store third-party applications remain separate via Flatpak/Flathub. Public `abhinavgiri45/giri-os` GitHub Releases must **never** be used for private beta distribution.

---

## 1. Exact Canonical GitHub Actions Configuration Contract (NO Aliases)

### Repository Secrets (3)
| Name | Purpose |
| :--- | :--- |
| `GIRI_B2_KEY_ID` | Bucket-restricted Backblaze B2 Application Key ID (never master key) |
| `GIRI_B2_APPLICATION_KEY` | Bucket-restricted Backblaze B2 Application Key |
| `GIRI_GITHUB_FALLBACK_PRIVATE_KEY` | Full PEM private key of `Giri OS Private Release Publisher` GitHub App |

### Repository Variables (6)
| Name | Expected Value |
| :--- | :--- |
| `GIRI_B2_BUCKET` | `giri-os-releases` *(replaces deprecated `GIRI_B2_BUCKET_NAME`; no alias accepted)* |
| `GIRI_B2_ENDPOINT` | `https://s3.us-west-004.backblazeb2.com` |
| `GIRI_B2_REGION` | `us-west-004` *(permanent/immutable per B2 bucket)* |
| `GIRI_GITHUB_FALLBACK_APP_ID` | *(owner supplies after creating GitHub App — do NOT invent)* |
| `GIRI_GITHUB_FALLBACK_INSTALLATION_ID` | *(owner supplies after installing App on private repo — do NOT invent)* |
| `GIRI_GITHUB_FALLBACK_REPOSITORY` | `abhinavgiri45/giri-os-private-releases` |

*(No `.env` or `.env.example` created. App ID and Installation ID are non-secret identifiers stored as Variables; only the PEM key and B2 keys are Secrets.)*

---

## 2. Official Provider Limits & Pricing Reference (Verified 2026-12-30)

- **Backblaze B2:** First `10 GB` storage free (no card for free tier); `$6.95/TB/mo` pay-as-you-go beyond `10 GB`; free egress up to `3×` avg monthly stored (`$0.01/GB` overage; free to Bandwidth Alliance partner CDNs); **region `us-west-004` is immutable after bucket creation**. Publisher cost guards cap uploads at `8 GiB` / `2.5×` egress.
- **Private GitHub Releases (fallback repo):** Strictly **under `2 GiB`** (`2,147,483,648` bytes) per asset, up to `1,000` assets per release. Assets `>= 2 GiB` are B2-only (`ASSET_TOO_LARGE_FOR_GITHUB` / `OVERSIZED_NO_B2_CONFIGURED`).

---

## 3. Owner Setup Guide (Manual Account-Level Actions — NOT Performed by Agent)

### A. Create Private Fallback Repository
1. On GitHub, create a **Private** repository named `abhinavgiri45/giri-os-private-releases` (completely independent of public `abhinavgiri45/giri-os`).
2. Add invited beta testers as read-only collaborators only when distributing a release.

### B. Create & Configure GitHub App: `Giri OS Private Release Publisher`
1. GitHub → **Settings → Developer settings → GitHub Apps → New GitHub App**.
2. Name: `Giri OS Private Release Publisher`.
3. Homepage URL: `https://giri-os.pages.dev` (or private repo URL).
4. **Webhooks:** Uncheck **Active** (disabled).
5. **Repository permissions:**
   - **Contents:** `Read and write`
   - **Metadata:** `Read-only`
   - **All other permissions:** `No access`
6. **Where can this GitHub App be installed?** Select **Only on this account**.
7. Click **Create GitHub App**.
8. **App ID location:** Shown at the top of the App's **General** page → save as Repository Variable `GIRI_GITHUB_FALLBACK_APP_ID` in `abhinavgiri45/giri-os`.
9. **PEM private key generation:** Scroll to **Private keys → Generate a private key**. Store the downloaded `.pem` outside any Git repository, copy its full contents directly into GitHub Actions Secret `GIRI_GITHUB_FALLBACK_PRIVATE_KEY` (never paste into chat or Git!), then securely delete the local copy (or keep in an encrypted password manager).
10. **Install on private fallback repo ONLY:** Click **Install App** → choose your account → **Only select repositories** → select **`giri-os-private-releases`** ONLY (do **NOT** grant access to `abhinavgiri45/giri-os`).
11. **Installation ID retrieval:** After installing, inspect the browser URL `https://github.com/settings/installations/<INSTALLATION_ID>` → copy that numeric `<INSTALLATION_ID>` into Repository Variable `GIRI_GITHUB_FALLBACK_INSTALLATION_ID`.
12. Set Repository Variable `GIRI_GITHUB_FALLBACK_REPOSITORY` = `abhinavgiri45/giri-os-private-releases`.

### C. Configure Backblaze B2 (Primary)
1. Ensure private bucket `giri-os-releases` exists in `us-west-004` (`https://s3.us-west-004.backblazeb2.com`), **SSE-B2 enabled**, **Object Lock disabled**.
2. Create a **bucket-restricted** Application Key scoped ONLY to `giri-os-releases` (never a master key).
3. Save `GIRI_B2_KEY_ID` and `GIRI_B2_APPLICATION_KEY` as Repository Secrets; save `GIRI_B2_BUCKET`, `GIRI_B2_ENDPOINT`, `GIRI_B2_REGION` as Repository Variables.
4. Create GitHub Environment `private-release-publish` with required reviewer approval for `.github/workflows/publish-private-release.yml`.

---

## 4. Publishing Flow & Emergency Fallback Procedure

- **Default production mode (`--mode both`):**
  1. Verifies canonical `manifest.json` + detached `gpgv` signature + exact file sizes + SHA-256 + no credential patterns.
  2. **PRIMARY FIRST:** Executes `tools/giri-b2-publish.sh` → uploads artifacts to `giri-os-releases` with `--sse AES256 --metadata sha256=<hex>`, verifies post-upload `ContentLength` & `Metadata.sha256` via `aws s3api head-object`, skips already-verified identical objects safely on resume, uploads `manifest.json.asc` + `manifest.json` LAST.
  3. **SECONDARY SECOND:** Executes `tools/giri-dual-publish.py` → signs RS256 JWT (`<= 600s`) via `openssl`, exchanges short-lived installation token scoped strictly to `giri-os-private-releases` (`contents: write`, `metadata: read`), verifies `GET /repos/<repo>` returns `private: true` (refuses public repos!), creates a **draft** release, uploads identical bytes (`< 2 GiB`), verifies post-upload asset size + `digest` (`sha256:...`), uploads `manifest.json.asc` + `manifest.json` LAST, flips `draft: false` only after every asset verifies.
  4. **Independent status reporting:** If one backend fails and the other succeeds, preserves the uploaded copy and reports **`overall: PARTIAL` (exit `75`)** — never falsely claims a complete dual-backend release.
- **Emergency fallback (`--mode secondary-only`):** Publishes directly to `abhinavgiri45/giri-os-private-releases` during a B2 outage (artifacts `< 2 GiB` only).
- **Primary-only (`--mode primary-only`):** Publishes to B2 only (required for `>= 2 GiB` artifacts).
- **Health checks (`--health-check`):** Probes B2 (`head-bucket`) and private GitHub (`GET /repos/...` checking `private: true`) independently.
- **Safe default:** Both `tools/giri-b2-publish.sh` and `tools/giri-dual-publish.py` default to `--dry-run`; live uploads require `--no-dry-run --approve-publish`.

---

## 5. CRITICAL: Private-Download Authorization Design & Release Blocker

**Publishing and downloading are separate security problems.**

- **Non-negotiable rule:** `GIRI_B2_KEY_ID`, `GIRI_B2_APPLICATION_KEY`, `GIRI_GITHUB_FALLBACK_PRIVATE_KEY`, installation tokens, and permanent credentials must **NEVER** be embedded in the Giri OS ISO, installed files, `giri-update-native`, manifests, logs, screenshots, or source code.
- **Current gap (RELEASE BLOCKER for automated in-OS private updates):** No server-side download-authorization broker is currently deployed to authenticate an invited tester's device and mint time-limited B2 presigned GET URLs or proxy private GitHub release downloads.
- **Safe options (awaiting owner approval — NO unapproved proxy or paid service created):**
  1. **Initial private beta ISO (`0.1.0-beta.1`):** Manual invited-tester distribution via **short-lived server-generated B2 presigned GET URLs** (`<= 15–60 min`, never logged in full — `stripUrlQueryForLog` redacts queries) OR read-only collaborator invite to `abhinavgiri45/giri-os-private-releases`.
  2. **Future automated in-OS private beta updates:** Separate owner-approved HTTPS auth broker verifying per-tester revocable bearer tokens → issuing short-lived presigned B2 GET URL (primary) or short-lived authenticated private GitHub stream (secondary), stripping query strings from all logs.

---

## 6. Credential Rotation & Revocation

- **B2 Application Key:** Create a new bucket-restricted key for `giri-os-releases`, update `GIRI_B2_KEY_ID` / `GIRI_B2_APPLICATION_KEY`, verify `--health-check`, then delete the old key in Backblaze console.
- **GitHub App Private Key:** Generate a second private key in App settings, update `GIRI_GITHUB_FALLBACK_PRIVATE_KEY`, verify `--health-check`, then revoke/delete the old key.
- **Compromise response:** Immediately delete the compromised B2 key / GitHub App key, pause update channels (`/etc/giri-update/paused`), revoke tester access if download links leaked, audit release manifests against the offline-pinned 40-hex GPG signing fingerprint.
- **Release signing key:** Independent of storage keys — remains strictly offline/air-gapped (not yet provisioned).

---

## 7. Known Limitations & Actual Validation Evidence

- **Production signing key:** NOT provisioned (checksum-only is **not** equivalent to signed release verification).
- **Live B2 / live GitHub App / live fallback repo:** NOT created, NOT configured, NOT tested.
- **Local evidence executed:** `tests/test_dual_private_publish.py` (`5/5 OK`), `tests/test_sbom_cve_scan.py` (`7/7 OK`), `sh -n` (`rc=0`), YAML `7/7` (`21/21` SHA pins), `py_compile` `35/35`, C++20 static audit clean.
- **Debian 12 CI evidence:** Pending owner-approved push to run GCC 12 `-Werror`, CTest `13/13` (`giri_test_giri_dual_storage`), ASan/UBSan, `shellcheck`, `cppcheck`, and live `openssl` RS256 signing.
