# Giri OS Security Policy

Giri OS welcomes responsible security research. This document describes how to report suspected vulnerabilities and what maintainers can currently commit to.

## Supported versions

Giri OS is under active development. Security support for a released version will be stated in that release's notes. Do not assume that an unreleased branch or an old ISO receives security updates.

| Version | Support status |
| --- | --- |
| Development branches (`main` and feature branches) | Best-effort triage; not a production security guarantee |
| Published releases | See the specific release notes |

## Reporting a vulnerability

**Please do not publish suspected vulnerabilities in public issues, discussions, or pull requests.**

Use GitHub's **Private vulnerability reporting** feature for this repository if it is enabled. If that option is unavailable, contact the repository maintainer privately through a verified contact channel listed on the repository owner's GitHub profile and ask for a secure reporting method.

Include, where possible:
- Affected component and commit, release, or package version.
- Impact and conditions required to reproduce the issue.
- A minimal proof of concept that does not access other people's data or disrupt systems.
- Relevant logs with passwords, tokens, personal data, and machine identifiers removed.

Do not include live credentials or private user data in the report.

## Response expectations

The maintainers will make a reasonable effort to acknowledge reports, investigate impact, coordinate a fix, and publish an advisory when appropriate. No fixed response or remediation deadline is promised at this stage.

Please allow maintainers reasonable time to investigate before public disclosure. Coordinated disclosure helps protect users.

## Security claims and verification

Security features must be described as implemented only after they have been verified in the corresponding source, build, and release. In particular, signed update metadata, package verification, application isolation, authentication controls, telemetry behavior, and secure boot or release signing must not be assumed from design documents alone.

A passing CI workflow is not a complete security audit and does not prove that an installed system is secure.
