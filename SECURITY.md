# Security Policy & Code Signing

## Supported Versions

Only the latest `2.4.x` release line receives security fixes and signed binary updates.

| Version | Supported |
| ------- | --------- |
| `2.4.x` | Yes |
| `< 2.4` | No |

## Reporting a Vulnerability

If you discover a security issue (for example in the Windows TSF COM server, Named Pipe IPC, low-level hook / `uinput` handling, or packaging scripts):

1. **Do not** disclose exploit details in a public GitHub Issue before a fix is released.
2. Open a private security advisory via GitHub **Security -> Advisories -> Report a vulnerability** on `https://github.com/victorpham1995/lotuskey`.
3. Include affected component, OS/version, reproduction steps, and impact assessment.

## Code Signing Policy (Windows)

Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).

### Build & Signing Integrity

- **Automated CI builds only:** Release binaries and installers are built exclusively by pinned GitHub Actions workflows (`.github/workflows/release.yml`), with third-party actions pinned by full commit SHA and minimal per-job permissions.
- **No manual developer workstation uploads:** Official Windows release packages (`LotusKey-*-win64-setup.exe`, `LotusKey-*-win64-portable.zip`, `LotusKey.exe`, `lotuskey_tsf64.dll`, `lotuskey_tsf32.dll`) are produced from clean tagged builds with `SHA256SUMS.txt` and GitHub build provenance attestations (`actions/attest-build-provenance`).
- **Role separation:** Under the SignPath Foundation policy, repository maintainers/authors submit commits and review pull requests, while designated approvers approve release tags before signed artifacts are published.
- **Zero telemetry / privacy guarantee:** LotusKey processes keystrokes strictly locally in memory (using `SecureZeroMemory` / `explicit_bzero` on buffers) and never records keystrokes to disk, diagnostics logs, or network endpoints. Password fields and elevated/UIPI contexts are bypassed automatically.
