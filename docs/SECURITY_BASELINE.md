# Giri OS Open-Source Security Baseline

This document records the minimum controls expected before a public production release. It is a plan and verification record, not a claim that every control is already implemented.

## Repository and source

- [ ] Review the complete Git history for credentials, private keys, personal data, and accidentally committed build artifacts.
- [ ] Rotate any credential that has ever been committed; deleting it from the current tree is insufficient.
- [ ] Review all third-party source, binary assets, notices, and licence compatibility.
- [ ] Keep secrets, signing keys, production credentials, user databases, and private test data outside Git.
- [ ] Require review for changes to authentication, privilege boundaries, update logic, release workflows, and package sources.

## GitHub controls (owner action may be required)

- [ ] Enable Dependabot alerts and security updates.
- [x] Enable secret scanning and push protection (verified enabled via `gh api` on 2026-12-30).
- [ ] Enable private vulnerability reporting.
- [ ] Protect the release/default branch (`main`) with pull requests and required checks.
- [ ] Require approval for workflow changes and restrict who can create releases.
- [ ] Set Actions workflow permissions to read-only by default; grant write permissions only to jobs that need them.
- [ ] Review Actions secrets and environments; never expose secrets to untrusted pull-request code.
- [ ] Require signed commits or signed release artifacts where operationally supported.

## Build and release integrity

- [x] Pin third-party GitHub Actions to reviewed full commit SHAs; automate update review via Dependabot.
- [ ] Generate reproducible build metadata and an SBOM for release artifacts (VM package SBOMs captured for Debian 12.15 and Debian 13.8; ISO-build SBOM automation pending).
- [ ] Sign release artifacts and publish checksums through a protected offline release-signing process.
- [ ] Verify signatures and repository metadata on the installed system before updates.
- [ ] Test downgrade, key-rotation, expired-metadata, missing-signature, and tampered-package failure paths against the production signing key.
- [ ] Do not call a release secure based only on a successful build or checksum generation.

## Operating-system security verification

- [ ] Review authentication, PAM configuration, password handling, account switching, and lock behavior.
- [ ] Review every privileged executable, setuid/setgid file, Polkit rule, systemd unit, and sudoers entry.
- [ ] Review filesystem permissions, service hardening, IPC boundaries, and process isolation.
- [ ] Review browser, network services, update client, package installation, recovery, and application compatibility boundaries.
- [ ] Verify user data protection, local storage permissions, network transport, logging, and telemetry behavior.
- [ ] Test on a real Debian 12 X11 session and supported hardware; label CI/Xvfb results as CI-only.

## Current automation introduced from `security/open-source-hardening` (`128ae90`)

- CodeQL analysis for C/C++ (`build-mode: none` until Debian 12 Qt6 container build is configured) and Python.
- Weekly Dependabot updates for GitHub Actions.
- Dependency review on pull requests.

These workflows require successful execution on GitHub before they can be considered operational. GitHub repository security settings are separate from committed workflow files and may require an owner to enable them.
