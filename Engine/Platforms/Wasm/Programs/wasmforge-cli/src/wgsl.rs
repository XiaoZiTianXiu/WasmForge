//! Static WebGPU WGSL parser, validator, and cross-browser / domestic-GPU portability linter
//! powered by WebGPU's official Rust shader front-end (`naga`).
//!
//! Accepts:
//! - A single `.wgsl` file
//! - A `WebGPUPrewarm-*.json` pack (lints every embedded `modules[].desc.code` WGSL shader!)
//! - A directory (recursively scans all `.wgsl` and `WebGPUPrewarm-*.json` files)

use naga::front::wgsl;
use naga::valid::{Capabilities, ValidationFlags, Validator};
use naga::{AddressSpace, BuiltIn, DerivativeControl, Expression, Handle, ImageClass, ImageDimension, ShaderStage, StorageFormat, TypeInner};
use rayon::prelude::*;
use serde::Serialize;
use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};
use std::time::Instant;
use walkdir::WalkDir;

#[derive(Debug, Serialize)]
pub struct WgslFinding {
    pub source: String,
    pub severity: &'static str,
    pub message: String,
}

#[derive(Debug, Serialize)]
pub struct WgslLintReport {
    pub modules_checked: usize,
    pub errors: usize,
    pub warnings: usize,
    pub elapsed_ms: u64,
    pub findings: Vec<WgslFinding>,
}

struct ShaderUnit {
    label: String,
    code: String,
}

fn collect_units(target: &Path) -> Result<Vec<ShaderUnit>, String> {
    let mut files: Vec<PathBuf> = Vec::new();
    if target.is_file() {
        files.push(target.to_path_buf());
    } else if target.is_dir() {
        for e in WalkDir::new(target).follow_links(false).into_iter().filter_map(|e| e.ok()) {
            if !e.file_type().is_file() {
                continue;
            }
            let p = e.path();
            let name = p.file_name().and_then(|s| s.to_str()).unwrap_or("");
            if name.ends_with(".wgsl")
                || (name.starts_with("WebGPUPrewarm-") && name.ends_with(".json"))
            {
                files.push(p.to_path_buf());
            }
        }
    } else {
        return Err(format!("path does not exist: {}", target.display()));
    }

    let mut units = Vec::new();
    for file in files {
        let name = file.file_name().and_then(|s| s.to_str()).unwrap_or("");
        if name.ends_with(".wgsl") {
            let code = fs::read_to_string(&file)
                .map_err(|e| format!("failed to read {}: {e}", file.display()))?;
            units.push(ShaderUnit {
                label: file.display().to_string(),
                code,
            });
        } else if name.ends_with(".json") {
            let text = fs::read_to_string(&file)
                .map_err(|e| format!("failed to read {}: {e}", file.display()))?;
            let val: serde_json::Value = serde_json::from_str(&text)
                .map_err(|e| format!("invalid JSON in {}: {e}", file.display()))?;
            if let Some(mods) = val.get("modules").and_then(|v| v.as_array()) {
                for (idx, m) in mods.iter().enumerate() {
                    if let Some(code) = m
                        .get("desc")
                        .and_then(|d| d.get("code"))
                        .and_then(|c| c.as_str())
                    {
                        let id = m.get("id").and_then(|v| v.as_str()).unwrap_or("mod");
                        units.push(ShaderUnit {
                            label: format!("{}#{}[{}]", file.display(), id, idx),
                            code: code.to_string(),
                        });
                    }
                }
            }
        }
    }
    Ok(units)
}

#[derive(Debug, Clone, Copy, Default)]
pub struct LintOptions {
    /// Enforce WebGPU Compatibility Mode restrictions (dpdxFine, sample_mask, cube-array, VS storage, bgra8 storage)
    pub compat_mode: bool,
    /// Enable conservative domestic GPU advisories (workgroup shared memory <= 16 KiB, invocations <= 256)
    pub domestic: bool,
}

fn estimate_type_bytes(module: &naga::Module, ty_handle: Handle<naga::Type>) -> u64 {
    match &module.types[ty_handle].inner {
        TypeInner::Scalar(s) => s.width as u64,
        TypeInner::Vector { size, scalar } => (*size as u64) * (scalar.width as u64),
        TypeInner::Matrix { columns, rows, scalar } => {
            (*columns as u64) * (*rows as u64) * (scalar.width as u64)
        }
        TypeInner::Atomic(s) => s.width as u64,
        TypeInner::Array { size, stride, .. } => match size {
            naga::ArraySize::Constant(n) => (n.get() as u64) * (*stride as u64),
            _ => 0,
        },
        TypeInner::Struct { span, .. } => *span as u64,
        _ => 0,
    }
}

fn collect_globals_in_func(
    module: &naga::Module,
    func: &naga::Function,
    visited: &mut HashSet<Handle<naga::Function>>,
    out_globals: &mut HashSet<Handle<naga::GlobalVariable>>,
) {
    for (_, expr) in func.expressions.iter() {
        if let Expression::GlobalVariable(gv) = *expr {
            out_globals.insert(gv);
        }
    }
    fn walk_block(
        module: &naga::Module,
        block: &naga::Block,
        visited: &mut HashSet<Handle<naga::Function>>,
        out_globals: &mut HashSet<Handle<naga::GlobalVariable>>,
    ) {
        for stmt in block.iter() {
            match stmt {
                naga::Statement::Call { function, .. } => {
                    if visited.insert(*function) {
                        let callee = &module.functions[*function];
                        collect_globals_in_func(module, callee, visited, out_globals);
                    }
                }
                naga::Statement::Block(b) => walk_block(module, b, visited, out_globals),
                naga::Statement::If { accept, reject, .. } => {
                    walk_block(module, accept, visited, out_globals);
                    walk_block(module, reject, visited, out_globals);
                }
                naga::Statement::Switch { cases, .. } => {
                    for c in cases {
                        walk_block(module, &c.body, visited, out_globals);
                    }
                }
                naga::Statement::Loop { body, continuing, .. } => {
                    walk_block(module, body, visited, out_globals);
                    walk_block(module, continuing, visited, out_globals);
                }
                _ => {}
            }
        }
    }
    walk_block(module, &func.body, visited, out_globals);
}

fn check_builtin_binding(binding: &Option<naga::Binding>, source: &str, severity: &'static str, findings: &mut Vec<WgslFinding>) {
    if let Some(naga::Binding::BuiltIn(bi)) = binding {
        match bi {
            BuiltIn::SampleMask => findings.push(WgslFinding {
                source: source.to_string(),
                severity,
                message: "uses @builtin(sample_mask), disallowed in WebGPU Compatibility Mode (GLES 3.1)".to_string(),
            }),
            BuiltIn::SampleIndex => findings.push(WgslFinding {
                source: source.to_string(),
                severity,
                message: "uses @builtin(sample_index), disallowed in WebGPU Compatibility Mode (GLES 3.1)".to_string(),
            }),
            _ => {}
        }
    }
}

fn check_compat_and_domestic(module: &naga::Module, source: &str, opts: LintOptions, findings: &mut Vec<WgslFinding>) {
    let strict_sev = if opts.compat_mode { "error" } else { "warning" };

    // 1. Check global types: texture_cube_array, bgra8unorm storage, workgroup memory total
    let mut workgroup_bytes = 0u64;
    for (_, gv) in module.global_variables.iter() {
        if gv.space == AddressSpace::WorkGroup {
            workgroup_bytes += estimate_type_bytes(module, gv.ty);
        }
        match &module.types[gv.ty].inner {
            TypeInner::Image { dim: ImageDimension::Cube, arrayed: true, .. } => {
                findings.push(WgslFinding {
                    source: source.to_string(),
                    severity: strict_sev,
                    message: "declares texture_cube_array, disallowed in WebGPU Compatibility Mode".to_string(),
                });
            }
            TypeInner::Image { class: ImageClass::Storage { format: StorageFormat::Bgra8Unorm, .. }, .. } => {
                findings.push(WgslFinding {
                    source: source.to_string(),
                    severity: strict_sev,
                    message: "uses bgra8unorm storage texture, unsupported in WebGPU Compatibility Mode".to_string(),
                });
            }
            _ => {}
        }
    }
    if workgroup_bytes > 16384 {
        findings.push(WgslFinding {
            source: source.to_string(),
            severity: "warning",
            message: format!(
                "uses {workgroup_bytes} B of workgroup shared memory (>16384 B may exceed conservative/legacy GPU limits)"
            ),
        });
    }

    // 2. Check entry points & functions for Fine derivatives, sample_mask/index, VS storage, workgroup invocations
    let check_func_derivs = |func: &naga::Function, findings: &mut Vec<WgslFinding>| {
        for (_, expr) in func.expressions.iter() {
            if let Expression::Derivative { ctrl: DerivativeControl::Fine, .. } = *expr {
                findings.push(WgslFinding {
                    source: source.to_string(),
                    severity: strict_sev,
                    message: "uses Fine derivative (dpdxFine/dpdyFine/fwidthFine), disallowed in WebGPU Compatibility Mode".to_string(),
                });
                break;
            }
        }
    };
    for (_, func) in module.functions.iter() {
        check_func_derivs(func, findings);
    }

    for ep in &module.entry_points {
        check_func_derivs(&ep.function, findings);
        for arg in &ep.function.arguments {
            check_builtin_binding(&arg.binding, source, strict_sev, findings);
            if let TypeInner::Struct { ref members, .. } = module.types[arg.ty].inner {
                for m in members {
                    check_builtin_binding(&m.binding, source, strict_sev, findings);
                }
            }
        }
        if let Some(ref res) = ep.function.result {
            check_builtin_binding(&res.binding, source, strict_sev, findings);
            if let TypeInner::Struct { ref members, .. } = module.types[res.ty].inner {
                for m in members {
                    check_builtin_binding(&m.binding, source, strict_sev, findings);
                }
            }
        }
        if ep.stage == ShaderStage::Vertex {
            let mut visited = HashSet::new();
            let mut globals = HashSet::new();
            collect_globals_in_func(module, &ep.function, &mut visited, &mut globals);
            let vs_storage_count = globals
                .iter()
                .filter(|g| matches!(module.global_variables[**g].space, AddressSpace::Storage { .. }))
                .count();
            if vs_storage_count > 0 {
                findings.push(WgslFinding {
                    source: source.to_string(),
                    severity: strict_sev,
                    message: format!(
                        "vertex entry `{}` reads {vs_storage_count} storage buffer(s) (Compatibility Mode defaults maxStorageBuffersInVertexStage=0)",
                        ep.name
                    ),
                });
            }
        }
        if ep.stage == ShaderStage::Compute {
            let inv = (ep.workgroup_size[0] as u64)
                * (ep.workgroup_size[1] as u64)
                * (ep.workgroup_size[2] as u64);
            if inv > 256 {
                findings.push(WgslFinding {
                    source: source.to_string(),
                    severity: "warning",
                    message: format!(
                        "compute entry `{}` requests {inv} invocations/workgroup (>256 may exceed conservative/legacy GPU limits)",
                        ep.name
                    ),
                });
            }
        }
    }
}

fn lint_single(unit: &ShaderUnit, opts: LintOptions) -> Vec<WgslFinding> {
    let mut findings = Vec::new();

    // Portability advisories (conservative domestic GPU & mobile/Firefox checks)
    if unit.code.contains("enable chromium_experimental_") {
        findings.push(WgslFinding {
            source: unit.label.clone(),
            severity: "warning",
            message: "uses non-standard `chromium_experimental_*` extension (unsupported on Firefox/Safari)".to_string(),
        });
    }
    if unit.code.contains("enable subgroups") {
        findings.push(WgslFinding {
            source: unit.label.clone(),
            severity: "warning",
            message: "requires WebGPU `subgroups` feature (desktop SM5/Nanite only; verify fallback on mobile/conservative GPUs)".to_string(),
        });
    }

    match wgsl::parse_str(&unit.code) {
        Err(err) => {
            findings.push(WgslFinding {
                source: unit.label.clone(),
                severity: "error",
                message: format!("WGSL parse error: {}", err.emit_to_string(&unit.code)),
            });
        }
        Ok(module) => {
            // Enable full desktop WebGPU capabilities so valid SM5/subgroup/f16 shaders aren't false-flagged
            let mut validator = Validator::new(ValidationFlags::all(), Capabilities::all());
            if let Err(err) = validator.validate(&module) {
                findings.push(WgslFinding {
                    source: unit.label.clone(),
                    severity: "error",
                    message: format!("WGSL validation error: {}", err.emit_to_string(&unit.code)),
                });
            }
            // Check storage-buffer binding density per shader (UE mobile/conservative GPUs often limit to 8-9)
            let storage_count = module
                .global_variables
                .iter()
                .filter(|(_, gv)| matches!(gv.space, naga::AddressSpace::Storage { .. }))
                .count();
            if storage_count > 10 {
                findings.push(WgslFinding {
                    source: unit.label.clone(),
                    severity: "warning",
                    message: format!(
                        "declares {storage_count} storage buffers (>10 may exceed conservative/mobile maxStorageBuffersPerShaderStage)"
                    ),
                });
            }
            if opts.compat_mode || opts.domestic {
                check_compat_and_domestic(&module, &unit.label, opts, &mut findings);
            }
        }
    }
    findings
}

/// Semantics-preserving WGSL minifier: strips line comments (`//`) and nested block comments (`/* ... */`),
/// collapses redundant whitespace, and removes unnecessary spaces around safe punctuation tokens.
/// Always validates the minified output with `naga::front::wgsl::parse_str`; if parsing fails on any
/// experimental extension syntax, returns the original `source` unchanged.
pub fn minify_wgsl(source: &str) -> String {
    let bytes = source.as_bytes();
    let len = bytes.len();
    let mut stripped = String::with_capacity(len);
    let mut i = 0;
    let mut block_depth = 0usize;

    while i < len {
        if block_depth > 0 {
            if i + 1 < len && bytes[i] == b'/' && bytes[i + 1] == b'*' {
                block_depth += 1;
                i += 2;
            } else if i + 1 < len && bytes[i] == b'*' && bytes[i + 1] == b'/' {
                block_depth -= 1;
                i += 2;
                if block_depth == 0 {
                    stripped.push(' ');
                }
            } else {
                i += 1;
            }
            continue;
        }
        if i + 1 < len && bytes[i] == b'/' && bytes[i + 1] == b'/' {
            i += 2;
            while i < len && bytes[i] != b'\n' {
                i += 1;
            }
            stripped.push('\n');
            continue;
        }
        if i + 1 < len && bytes[i] == b'/' && bytes[i + 1] == b'*' {
            block_depth = 1;
            i += 2;
            continue;
        }
        // Preserve UTF-8 characters safely
        let ch = source[i..].chars().next().unwrap();
        stripped.push(ch);
        i += ch.len_utf8();
    }

    // Token-aware whitespace compaction: preserve single spaces between adjacent word chars
    // and between operators that could merge (e.g. `- -`, `+ +`, `/ *`, `< <`, `> >`).
    let mut out = String::with_capacity(stripped.len());
    let mut pending_space = false;
    let mut last_byte: Option<u8> = None;

    let is_word = |b: u8| b.is_ascii_alphanumeric() || b == b'_' || b == b'.';
    let could_merge_op = |a: u8, b: u8| {
        matches!(
            (a, b),
            (b'-', b'-')
                | (b'+', b'+')
                | (b'/', b'/')
                | (b'/', b'*')
                | (b'*', b'/')
                | (b'<', b'<')
                | (b'<', b'=')
                | (b'>', b'>')
                | (b'>', b'=')
                | (b'&', b'&')
                | (b'|', b'|')
                | (b'=', b'=')
                | (b'!', b'=')
                | (b'-', b'>')
        )
    };

    for ch in stripped.chars() {
        if ch.is_whitespace() {
            if last_byte.is_some() {
                pending_space = true;
            }
            continue;
        }
        let next_b = if ch.is_ascii() { ch as u8 } else { b'_' };
        if pending_space {
            if let Some(prev) = last_byte {
                if (is_word(prev) && is_word(next_b)) || could_merge_op(prev, next_b) {
                    out.push(' ');
                }
            }
            pending_space = false;
        }
        out.push(ch);
        last_byte = Some(next_b);
    }

    if out.len() >= source.len() {
        return source.to_string();
    }
    // Verify with naga parser so we never risk shipping malformed WGSL
    if wgsl::parse_str(&out).is_ok() {
        out
    } else {
        source.to_string()
    }
}

pub fn lint_wgsl_with_options(target: &Path, opts: LintOptions) -> Result<WgslLintReport, String> {
    let t0 = Instant::now();
    let units = collect_units(target)?;
    let findings: Vec<WgslFinding> = units
        .par_iter()
        .flat_map(|u| lint_single(u, opts))
        .collect();
    let errors = findings.iter().filter(|f| f.severity == "error").count();
    let warnings = findings.iter().filter(|f| f.severity == "warning").count();
    Ok(WgslLintReport {
        modules_checked: units.len(),
        errors,
        warnings,
        elapsed_ms: t0.elapsed().as_millis() as u64,
        findings,
    })
}

#[allow(dead_code)]
pub fn lint_wgsl(target: &Path) -> Result<WgslLintReport, String> {
    lint_wgsl_with_options(target, LintOptions::default())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn wgsl_lint_accepts_valid_and_rejects_broken_shader() {
        let dir = std::env::temp_dir().join(format!("wasmforge_wgsl_test_{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();

        let good = dir.join("good.wgsl");
        fs::write(&good, "@compute @workgroup_size(1) fn main() {}\n").unwrap();
        let r_good = lint_wgsl(&good).unwrap();
        assert_eq!(r_good.modules_checked, 1);
        assert_eq!(r_good.errors, 0);

        let bad = dir.join("bad.wgsl");
        fs::write(&bad, "@compute @workgroup_size(1) fn main() { let x: u32 = true; }\n").unwrap();
        let r_bad = lint_wgsl(&bad).unwrap();
        assert_eq!(r_bad.modules_checked, 1);
        assert!(r_bad.errors >= 1);

        let verbose = "// header comment\n/* nested /* block */ comment */\n@compute @workgroup_size(1, 1, 1)\nfn main(@builtin(global_invocation_id) id : vec3<u32>) {\n    let a : u32 = id.x + 1u;\n    _ = a;\n}\n";
        let min = minify_wgsl(verbose);
        assert!(min.len() < verbose.len() * 3 / 4, "expected >25% shrink: {min}");
        assert!(wgsl::parse_str(&min).is_ok());

        let _ = fs::remove_dir_all(&dir);
    }

    fn lint_src(code: &str, opts: LintOptions) -> WgslLintReport {
        let nanos = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let file = std::env::temp_dir().join(format!("wf_wgsl_{}_{nanos}.wgsl", std::process::id()));
        fs::write(&file, code).unwrap();
        let r = lint_wgsl_with_options(&file, opts).unwrap();
        let _ = fs::remove_file(&file);
        r
    }

    #[test]
    fn compat_flags_fine_derivative() {
        let code = "@fragment fn fs(@location(0) uv: vec2<f32>) -> @location(0) vec4<f32> { return vec4<f32>(dpdxFine(uv), 0.0, 1.0); }\n";
        let r = lint_src(code, LintOptions { compat_mode: true, domestic: false });
        assert!(r.findings.iter().any(|f| f.severity == "error" && f.message.contains("Fine derivative")));
    }

    #[test]
    fn compat_flags_sample_mask_and_index() {
        let code = "@fragment fn fs(@builtin(sample_index) si: u32) -> @builtin(sample_mask) u32 { return 1u << si; }\n";
        let r = lint_src(code, LintOptions { compat_mode: true, domestic: false });
        assert!(r.findings.iter().any(|f| f.severity == "error" && f.message.contains("sample_index")));
        assert!(r.findings.iter().any(|f| f.severity == "error" && f.message.contains("sample_mask")));
    }

    #[test]
    fn compat_flags_cube_array() {
        let code = "@group(0) @binding(0) var tc: texture_cube_array<f32>; @fragment fn fs() -> @location(0) vec4<f32> { _ = tc; return vec4<f32>(1.0); }\n";
        let r = lint_src(code, LintOptions { compat_mode: true, domestic: false });
        assert!(r.findings.iter().any(|f| f.severity == "error" && f.message.contains("texture_cube_array")));
    }

    #[test]
    fn compat_flags_vertex_storage_buffer() {
        let code = "@group(0) @binding(0) var<storage, read> buf: array<vec4<f32>>; @vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> { return buf[i]; }\n";
        let r = lint_src(code, LintOptions { compat_mode: true, domestic: false });
        assert!(r.findings.iter().any(|f| f.severity == "error" && f.message.contains("storage buffer")));
    }

    #[test]
    fn domestic_warns_large_workgroup_memory_and_invocations() {
        let code = "var<workgroup> shared_data: array<vec4<f32>, 1200>; @compute @workgroup_size(16, 32, 1) fn cs(@builtin(local_invocation_index) idx: u32) { shared_data[idx] = vec4<f32>(1.0); }\n";
        let r = lint_src(code, LintOptions { compat_mode: false, domestic: true });
        assert!(r.findings.iter().any(|f| f.severity == "warning" && f.message.contains("workgroup shared memory")));
        assert!(r.findings.iter().any(|f| f.severity == "warning" && f.message.contains("invocations/workgroup")));
    }
}
