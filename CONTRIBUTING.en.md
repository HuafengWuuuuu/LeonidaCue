# Contributing

[简体中文](CONTRIBUTING.md) · **English**

Thank you for reporting issues, improving code or adding documentation to Leonida Cue Native.

## Before you start

- Search existing issues first to avoid duplicates.
- Use only source code, scripts and documentation that this project allows you to share publicly.
- Do not commit game files, subtitle packs, pregenerated indexes, recordings, diagnostic data, personal paths or release artifacts.
- For third-party code, document its source and license in `THIRD_PARTY_NOTICES.md` and the corresponding license file under `third_party/`.

## Building locally

Follow the [build guide](docs/BUILD.en.md) to prepare Python, MSVC, the VISE SDK and local test resources. Store paths in `LeonidaCue.local/paths.json` alongside the repository to keep personal settings outside it.

```cmd
python -m pip install -r requirements-dev.txt
python scripts/build.py
python scripts/catalog.py
python scripts/test.py --installer
```

Use game assets and subtitle packs only for local verification. Keep them out of Git commits and pull request attachments.

## Submitting changes

- Aim to address one issue per pull request.
- Describe the purpose, scope and tests you ran.
- Update installer tests when changing the installer.
- Add or update offline unit tests when changing runtime behavior.
- Write public documentation for players and contributors and avoid machine-specific paths.

Run `git diff --check` and relevant tests before submitting. Mention any checks you could not run in the pull request.

## Reporting bugs

Use the repository's issue template. Include the launcher, game build, VISE version, reproduction steps and relevant log excerpts. Remove usernames, game paths and other private information.
