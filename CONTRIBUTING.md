# Contributing to WasmForge

Thank you for contributing to **WasmForge**!

## Licensing & Clean-Room Rules
1. **Engine Modifications (`Engine/` outside standalone tools)**: All contributions to Unreal Engine code or modified engine modules are submitted under the **Unreal Engine End User License Agreement** (`LICENSE.md`), with no additional restrictions.
2. **Standalone Tools (`Engine/Platforms/Wasm/Programs/WasmNetGateway/`)**: Contributions to standalone non-derivative tools are dual-licensed under **MIT OR Apache-2.0**.
3. **No Unauthorized Third-Party Code or Prebuilt Proprietary Binaries**:
   - Do not submit code copied from EULA-restricted pre-5.9 forks or proprietary third-party forks.
   - Never commit compiled static libraries (`.a`, `.lib`), `.dll`, `.exe`, `.pdb`, or machine-specific paths. All optional Wasm third-party libraries must be built locally via `Engine/Platforms/Wasm/Build/BuildThirdParty.py` into `Intermediate/`.

## Community
- **QQ Group**: `597551670`
- **GitHub Discussions**: https://github.com/XiaoZiTianXiu/WasmForge/discussions

## Local Verification Before Opening a PR
Run the hygiene & unit test checks before submitting:
```bash
python Engine/Platforms/Wasm/Build/Tools/WasmForgeAudit.py
python Engine/Platforms/Wasm/Build/Tools/WasmSpatialChunks.py --self-test
cargo test --manifest-path Engine/Platforms/Wasm/Programs/WasmNetGateway/Cargo.toml
```
