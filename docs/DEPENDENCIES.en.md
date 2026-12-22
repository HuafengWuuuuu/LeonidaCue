# Dependencies and references

[简体中文](DEPENDENCIES.md) · **English**

## Runtime and build

- VODKA and LARP share the [VISE](https://github.com/letilav0/VISE) C ABI for plugin callbacks and the Luau runtime for the settings panel. Builds require VISE x64 SDK headers.
- [MinHook 1.3.4](https://github.com/TsudaKageyu/minhook/tree/c3fcafdc10146beb5919319d0683e44e3c30d537) lets the mod observe audio processing in the current game process. The repository includes the required x64 source under its [original license](../third_party/minhook/LICENSE.txt).
- The Windows SDK and MSVC provide the native build environment. The local indexing tool uses .NET Framework 4.8 and SQLite supplied with Windows.

## Data and tools

- [GTAVI LocalizationPlus Translations v1.3.0](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.3.0) supplies Simplified Chinese translations, original text and timings. Both packages include the same bilingual `catalog.bin` and its `catalog.version` checksum file. The upstream archive and intermediate databases stay local. See [third-party notices](../THIRD_PARTY_NOTICES.en.md) for licensing details.
- Development builds, source exports and installer tests use the Python 3.11+ standard library. Additional dependencies are only for offline analysis and tests. Capstone inspects instructions, Unicorn tests synthetic objects and Lupa checks the panel. See [development dependencies](../requirements-dev.txt) for versions.


See [the third-party notices](../THIRD_PARTY_NOTICES.en.md) for full licensing details and attribution.
