# Security Policy

## Supported Versions

Only the latest `2.5.x` release line receives security fixes and binary updates.

| Version | Supported |
| ------- | --------- |
| `2.5.x` | Yes |
| `< 2.5` | No |

## Reporting a Vulnerability

If you discover a security issue (for example in the Windows TSF COM server, Named Pipe IPC, low-level hook / `uinput` handling, or packaging scripts):

1. **Do not** disclose exploit details in a public GitHub Issue before a fix is released.
2. Open a private security advisory via GitHub **Security -> Advisories -> Report a vulnerability** on `https://github.com/victorpham1995/lotuskey`.
3. Include affected component, OS/version, reproduction steps, and impact assessment.

## Build Integrity & Privacy

- **Automated CI builds:** Release binaries and installers are built by pinned GitHub Actions workflows (`.github/workflows/release.yml`), with third-party actions pinned by full commit SHA and minimal per-job permissions.
- **Checksums & build provenance:** Official release packages include `SHA256SUMS.txt` and GitHub build provenance attestations (`actions/attest-build-provenance`).
- **Zero telemetry / privacy guarantee:** LotusKey processes keystrokes strictly locally in memory (using `SecureZeroMemory` / `explicit_bzero` on buffers) and never records keystrokes to disk, diagnostics logs, or network endpoints. Password fields and elevated/UIPI contexts are bypassed automatically.
