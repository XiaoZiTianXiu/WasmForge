# wasmforge-delta-wasm

Zero-dependency, standalone Rust `wasm32` decoder for the **WasmForge Delta Patch (`WFDP` v1)** format used by OPFS binary delta hot updates (`wasmforge-cli diff` + `wasm-opfs-cache.js`), independently dual-licensed under **MIT OR Apache-2.0**.

## Exports

- `wf_delta_target_size(delta_ptr, delta_len) -> i64`: validates the 64-byte `WFDP` v1 header and returns the target output byte length (`-1` on error).
- `wf_delta_apply(base_ptr, base_len, delta_ptr, delta_len, out_ptr, out_cap) -> i64`: applies `OP_COPY` (`1`) and `OP_INSERT` (`2`) opcodes into `out_ptr`, returning exact bytes written (`< 0` on bounds/format error).

## Test & Build

```bash
cd Engine/Platforms/Wasm/Programs/wasmforge-delta-wasm
cargo test
# Optional wasm32 cdylib build (requires: rustup target add wasm32-unknown-unknown):
cargo build --release --target wasm32-unknown-unknown
```
