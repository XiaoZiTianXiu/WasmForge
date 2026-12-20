//! WasmForge CLI — Zero-Python, single-binary Rust toolchain for Unreal Engine 5.9 Wasm / WebGPU.

mod analyze;
mod check;
mod compress;
mod delta;
mod prewarm;
mod relayout;
mod server;
mod symbolicate;
mod util;
mod wasm_inspect;
mod wgsl;
mod xinchuang;

use clap::{Parser, Subcommand};
use std::fs;
use std::path::PathBuf;
use std::process::ExitCode;

#[derive(Parser)]
#[command(
    name = "wasmforge-cli",
    version,
    about = "WasmForge single-binary Rust toolchain: COOP/COEP server, PSO prewarm capture & packer, parallel Brotli-11, stage verifier, size analyzer, and naga WGSL linter."
)]
struct Cli {
    #[command(subcommand)]
    command: Commands,
}

#[derive(Subcommand)]
enum Commands {
    /// Serve a staged Wasm build with COOP/COEP/CORP, Range 206, and transparent Brotli (.br) negotiation
    Serve {
        /// Staged Wasm directory (contains index.html & wasm-cache.json)
        #[arg(long)]
        root: PathBuf,
        #[arg(long, default_value = "127.0.0.1")]
        bind: String,
        #[arg(long, default_value_t = 8800)]
        port: u16,
        #[arg(long, default_value_t = 1)]
        port_tries: u16,
        /// Relative page URL to open automatically in the default browser (e.g. index.html?ue-session=1)
        #[arg(long)]
        open: Option<String>,
        /// Exit automatically N seconds after the last ?ue-session=1 browser tab closes
        #[arg(long)]
        exit_after_session: Option<f64>,
        /// Allow serving unlisted files under root (development)
        #[arg(long)]
        serve_any_file: bool,
        /// Send immutable long-lived Cache-Control headers for static assets
        #[arg(long)]
        immutable: bool,
        /// Additional allowed Host names (anti-DNS-rebinding allowlist)
        #[arg(long)]
        allow_host: Vec<String>,
        /// Append NDJSON request/byte-range log lines to this file (input for `wasmforge-cli relayout --trace`)
        #[arg(long)]
        log_json: Option<PathBuf>,
    },

    /// WebGPU PSO prewarm capture server & offline packer (replaces prewarm_pack.py + WasmPrewarmCapture.py)
    Prewarm {
        #[command(subcommand)]
        action: PrewarmAction,
    },

    /// Multi-core parallel Brotli compressor for staged Wasm folders (10-30x faster than Python)
    Compress {
        /// Staged Wasm directory
        #[arg(long)]
        stage: PathBuf,
        /// Brotli compression quality (1-11; 11 for Release/Shipping, 5 for fast Development)
        #[arg(long, default_value_t = 11)]
        quality: u32,
        /// LZ77 window bits (10-24; 24 matches UAT Release)
        #[arg(long, default_value_t = 24)]
        lgwin: u32,
        /// Minimum size savings ratio required to keep a .br sidecar (default 0.05 = 5%)
        #[arg(long, default_value_t = 0.05)]
        min_savings: f64,
        /// Re-compress even when an up-to-date .br sidecar already exists
        #[arg(long)]
        force: bool,
        /// Worker thread count (0 = all logical CPU cores)
        #[arg(long, default_value_t = 0)]
        threads: usize,
        /// Do not update "br" byte counts inside wasm-cache.json
        #[arg(long)]
        no_refresh_cache: bool,
        /// Match UAT WriteBrotliSiblings rules: skip .ucas containers, Manifest_*, files < 1024 B
        #[arg(long)]
        skip_containers: bool,
        /// Additional stage-relative paths to exclude (repeatable)
        #[arg(long)]
        exclude: Vec<String>,
        /// Output report as JSON
        #[arg(long)]
        json: bool,
    },

    /// Multi-core parallel stage integrity verifier (replaces check_stage.py)
    Check {
        /// Staged Wasm directory
        stage: PathBuf,
        /// Output report as JSON
        #[arg(long)]
        json: bool,
    },

    /// Analyze stage raw/wire size, First-Paint payload, transfer estimates, and lightweighting advice
    Analyze {
        /// Staged Wasm directory
        stage: PathBuf,
        /// Output report as JSON
        #[arg(long)]
        json: bool,
    },

    /// Statically validate WGSL shaders (standalone .wgsl or WebGPUPrewarm-*.json packs) with naga
    WgslLint {
        /// Path to a .wgsl file, WebGPUPrewarm-*.json pack, or directory to scan recursively
        path: PathBuf,
        /// Output report as JSON
        #[arg(long)]
        json: bool,
        /// Treat portability warnings as non-zero exit
        #[arg(long)]
        deny_warnings: bool,
        /// Enforce WebGPU Compatibility Mode restrictions (dpdxFine, sample_mask, texture_cube_array, VS storage, bgra8 storage)
        #[arg(long)]
        compat_mode: bool,
        /// Report conservative domestic GPU advisories (workgroup shared memory > 16 KiB, invocations > 256)
        #[arg(long)]
        domestic: bool,
    },

    /// Inspect a .wasm binary (Memory64/wasm32, SIMD128, Relaxed-SIMD, atomics) and report domestic OS/CPU/browser verdicts
    InspectWasm {
        /// Path to a .wasm binary file
        file: PathBuf,
        /// Output report as JSON
        #[arg(long)]
        json: bool,
    },

    /// Generate WFDP binary delta patches (patches/*.wfdelta + wasm-delta.json) between two staged builds for OPFS hot updates
    Diff {
        /// Previous staged Wasm directory (v1)
        #[arg(long)]
        old: PathBuf,
        /// New staged Wasm directory (v2)
        #[arg(long)]
        new: PathBuf,
        /// Output stage directory receiving patches/ and wasm-delta.json (defaults to --new)
        #[arg(long)]
        out: Option<PathBuf>,
        /// Brotli compression quality for .wfdelta.br sidecars (1-11)
        #[arg(long, default_value_t = 11)]
        quality: u32,
        #[arg(long)]
        json: bool,
    },

    /// Apply a WFDP binary delta patch offline and verify cryptographic SHA-1 digests
    Patch {
        #[arg(long)]
        base: PathBuf,
        #[arg(long)]
        patch: PathBuf,
        #[arg(long)]
        out: PathBuf,
    },

    /// Reorder IoStore (.ucas/.utoc) physical blocks so boot-hot blocks sit at byte offset 0 (ready for UAT -WasmRelayoutDir=)
    Relayout {
        /// Staged Wasm directory containing Content/Paks/*.ucas + .utoc
        #[arg(long)]
        stage: PathBuf,
        /// Optional NDJSON byte-range trace log captured by `serve --log-json`; omitted uses static boot heuristic
        #[arg(long)]
        trace: Option<PathBuf>,
        /// Output directory receiving relaid .ucas/.utoc pairs (pass to UAT as -WasmRelayoutDir=<out>)
        #[arg(long)]
        out: PathBuf,
        #[arg(long)]
        json: bool,
    },
    /// Symbolicate browser Wasm crash stack traces using Emscripten .symbols / .psym debug files (Wasm-Debug/)
    Symbolicate {
        /// Path to a .symbols/.psym file or Wasm-Debug directory containing one
        #[arg(long)]
        symbols: PathBuf,
        /// Path to a text file containing the browser stack trace (omit to read from stdin)
        #[arg(long)]
        trace: Option<PathBuf>,
        #[arg(long)]
        json: bool,
    },

    /// Audit a staged Wasm build for domestic OS/CPU/GPU and air-gapped intranet readiness (0-100 score, A-D grade)
    XinchuangAudit {
        /// Staged Wasm directory
        stage: PathBuf,
        /// Output report as JSON
        #[arg(long)]
        json: bool,
    },
}

#[derive(Subcommand)]
enum PrewarmAction {
    /// Serve the stage in ?prewarm=capture mode, receive uploaded PSOs, pack, install, and write back
    Capture {
        #[arg(long)]
        stage: PathBuf,
        /// Optional UE project root to auto-write <Project>/Build/Wasm/PipelinePrewarm/WebGPUPrewarm-*.json
        #[arg(long)]
        project_dir: Option<PathBuf>,
        /// Optional output directory to also copy WebGPUPrewarm-*.json into
        #[arg(long)]
        out_dir: Option<PathBuf>,
        #[arg(long, default_value = "127.0.0.1")]
        bind: String,
        #[arg(long, default_value_t = 8910)]
        port: u16,
        #[arg(long, default_value = "auto")]
        tier: String,
        #[arg(long, default_value_t = 15)]
        capture_seconds: u32,
        #[arg(long, default_value_t = 4.0)]
        after_ready: f64,
        #[arg(long)]
        no_browser: bool,
        #[arg(long)]
        auto_exit: bool,
        /// Disable naga-verified WGSL comment/whitespace minification inside the packed prewarm JSON
        #[arg(long)]
        no_minify_wgsl: bool,
    },
    /// Pack one or more webgpu-capture.json files offline and optionally install into --stage
    Pack {
        /// Input capture JSON files
        captures: Vec<PathBuf>,
        #[arg(long)]
        stage: PathBuf,
        #[arg(long)]
        out: Option<PathBuf>,
        #[arg(long)]
        project_dir: Option<PathBuf>,
        #[arg(long, default_value_t = 4.0)]
        after_ready: f64,
        #[arg(long, default_value_t = 16)]
        in_flight: u32,
        #[arg(long, default_value_t = 128)]
        module_kb_per_frame: u32,
        #[arg(long, default_value_t = 0)]
        max_pipelines: usize,
        /// Also install the generated pack directly into --stage
        #[arg(long)]
        install: bool,
        /// Disable naga-verified WGSL comment/whitespace minification inside the packed prewarm JSON
        #[arg(long)]
        no_minify_wgsl: bool,
    },
}

#[tokio::main]
async fn main() -> ExitCode {
    let cli = Cli::parse();
    match run(cli).await {
        Ok(code) => code,
        Err(err) => {
            eprintln!("wasmforge-cli error: {err}");
            ExitCode::from(1)
        }
    }
}

async fn run(cli: Cli) -> Result<ExitCode, String> {
    match cli.command {
        Commands::Serve {
            root,
            bind,
            port,
            port_tries,
            open,
            exit_after_session,
            serve_any_file,
            immutable,
            allow_host,
            log_json,
        } => {
            server::run_server(server::ServeConfig {
                root,
                bind,
                port,
                port_tries,
                open_page: open,
                exit_after_session_s: exit_after_session,
                serve_any_file,
                immutable,
                allow_hosts: allow_host,
                log_json,
                prewarm: None,
            })
            .await?;
            Ok(ExitCode::SUCCESS)
        }

        Commands::Prewarm { action } => match action {
            PrewarmAction::Capture {
                stage,
                project_dir,
                out_dir,
                bind,
                port,
                tier,
                capture_seconds,
                after_ready,
                no_browser,
                auto_exit,
                no_minify_wgsl,
            } => {
                if !stage.join("wasm-cache.json").is_file() {
                    return Err(format!(
                        "{} has no wasm-cache.json (package the stage first)",
                        stage.display()
                    ));
                }
                let tier_q = if tier != "auto" {
                    format!("&tier={tier}")
                } else {
                    String::new()
                };
                let open_page = if no_browser {
                    None
                } else {
                    Some(format!(
                        "index.html?prewarm=capture&prewarm_capture_s={}&prewarm_upload={}{}",
                        capture_seconds.max(1),
                        server::PREWARM_UPLOAD_PATH,
                        tier_q
                    ))
                };
                server::run_server(server::ServeConfig {
                    root: stage,
                    bind,
                    port,
                    port_tries: 10,
                    open_page,
                    exit_after_session_s: None,
                    serve_any_file: false,
                    immutable: false,
                    allow_hosts: vec![],
                    log_json: None,
                    prewarm: Some(server::PrewarmConfig {
                        project_dir,
                        out_dir,
                        pack_opts: prewarm::PackOptions {
                            after_ready_s: after_ready,
                            minify_wgsl: !no_minify_wgsl,
                            ..Default::default()
                        },
                        auto_exit,
                    }),
                })
                .await?;
                Ok(ExitCode::SUCCESS)
            }
            PrewarmAction::Pack {
                captures,
                stage,
                out,
                project_dir,
                after_ready,
                in_flight,
                module_kb_per_frame,
                max_pipelines,
                install,
                no_minify_wgsl,
            } => {
                if captures.is_empty() {
                    return Err("provide at least one capture JSON file".to_string());
                }
                let mut cap_vals = Vec::with_capacity(captures.len());
                for p in &captures {
                    let raw = fs::read_to_string(p)
                        .map_err(|e| format!("read {}: {e}", p.display()))?;
                    let val: serde_json::Value = serde_json::from_str(&raw)
                        .map_err(|e| format!("parse {}: {e}", p.display()))?;
                    cap_vals.push(val);
                }
                let listing: Vec<serde_json::Value> = serde_json::from_str(
                    &fs::read_to_string(stage.join("wasm-cache.json"))
                        .map_err(|e| format!("read wasm-cache.json: {e}"))?,
                )
                .map_err(|e| format!("parse wasm-cache.json: {e}"))?;
                let tier = cap_vals[0]
                    .get("tier")
                    .and_then(|v| v.as_str())
                    .map(prewarm::tier_id)
                    .unwrap_or("desktop");
                let stamp = prewarm::compute_stage_stamp(&stage, &listing, tier)?;
                let opts = prewarm::PackOptions {
                    after_ready_s: after_ready,
                    in_flight,
                    module_kb_per_frame,
                    max_pipelines,
                    minify_wgsl: !no_minify_wgsl,
                };
                let (pack, resolved_tier, fmt) = prewarm::build_pack(&cap_vals, &stamp, &opts)?;
                let pack_file = format!("WebGPUPrewarm-{fmt}.json");
                let bytes = serde_json::to_vec(&pack).map_err(|e| format!("serialize: {e}"))?;

                if let Some(ref out_dir) = out {
                    let dest = out_dir.join(&pack_file);
                    util::atomic_write(&dest, &bytes)
                        .map_err(|e| format!("write {}: {e}", dest.display()))?;
                    println!("wrote {}", dest.display());
                }
                if let Some(ref proj) = project_dir {
                    let dest = proj
                        .join("Build")
                        .join("Wasm")
                        .join("PipelinePrewarm")
                        .join(&pack_file);
                    util::atomic_write(&dest, &bytes)
                        .map_err(|e| format!("write {}: {e}", dest.display()))?;
                    println!("wrote {}", dest.display());
                }
                if install {
                    let installed = prewarm::install_pack_into_stage(&stage, &pack)?;
                    println!("installed {}", installed.display());
                }
                println!(
                    "packed {pack_file}: tier={resolved_tier}, modules={}, pipelines={}, size={:.1} KiB",
                    pack["modules"].as_array().map(|a| a.len()).unwrap_or(0),
                    pack["pipelines"].as_array().map(|a| a.len()).unwrap_or(0),
                    bytes.len() as f64 / 1024.0
                );
                Ok(ExitCode::SUCCESS)
            }
        },

        Commands::Compress {
            stage,
            quality,
            lgwin,
            min_savings,
            force,
            threads,
            no_refresh_cache,
            skip_containers,
            exclude,
            json,
        } => {
            let report = compress::compress_stage(
                &stage,
                &compress::CompressOptions {
                    quality,
                    lgwin,
                    min_savings_ratio: min_savings,
                    force,
                    threads,
                    refresh_cache_list: !no_refresh_cache,
                    skip_containers,
                    exclude,
                },
            )?;
            if json {
                println!(
                    "{}",
                    serde_json::to_string_pretty(&report).unwrap_or_default()
                );
            } else {
                let raw_mb = report.raw_bytes as f64 / (1024.0 * 1024.0);
                let br_mb = report.br_bytes as f64 / (1024.0 * 1024.0);
                let saved_pct = if report.raw_bytes > 0 {
                    (1.0 - (report.br_bytes as f64 / report.raw_bytes as f64)) * 100.0
                } else {
                    0.0
                };
                println!(
                    "wasmforge-cli compress: q{quality} finished in {:.2}s | compressed={}, fresh={}, dropped={} | {:.2} MiB -> {:.2} MiB (-{:.1}%)",
                    report.elapsed_ms as f64 / 1000.0,
                    report.files_compressed,
                    report.files_skipped_fresh,
                    report.files_dropped_incompressible,
                    raw_mb,
                    br_mb,
                    saved_pct
                );
            }
            Ok(ExitCode::SUCCESS)
        }

        Commands::Check { stage, json } => {
            let report = check::check_stage(&stage)?;
            if json {
                println!(
                    "{}",
                    serde_json::to_string_pretty(&report).unwrap_or_default()
                );
            } else {
                for item in &report.checks {
                    println!("{} {}", if item.pass { "pass" } else { "FAIL" }, item.message);
                }
                println!(
                    "wasmforge-cli check: {} ({} checks in {:.2}s)",
                    if report.passed { "PASSED" } else { "FAILED" },
                    report.checks.len(),
                    report.elapsed_ms as f64 / 1000.0
                );
            }
            Ok(if report.passed {
                ExitCode::SUCCESS
            } else {
                ExitCode::from(1)
            })
        }

        Commands::Analyze { stage, json } => {
            let analysis = analyze::analyze_stage(&stage)?;
            if json {
                println!(
                    "{}",
                    serde_json::to_string_pretty(&analysis).unwrap_or_default()
                );
            } else {
                analyze::print_analysis(&analysis);
            }
            Ok(ExitCode::SUCCESS)
        }

        Commands::WgslLint {
            path,
            json,
            deny_warnings,
            compat_mode,
            domestic,
        } => {
            let report = wgsl::lint_wgsl_with_options(
                &path,
                wgsl::LintOptions {
                    compat_mode,
                    domestic,
                },
            )?;
            if json {
                println!(
                    "{}",
                    serde_json::to_string_pretty(&report).unwrap_or_default()
                );
            } else {
                for f in &report.findings {
                    println!("[{}] {} — {}", f.severity.to_uppercase(), f.source, f.message);
                }
                println!(
                    "wasmforge-cli wgsl-lint: checked {} modules ({} errors, {} warnings) in {:.2}s",
                    report.modules_checked,
                    report.errors,
                    report.warnings,
                    report.elapsed_ms as f64 / 1000.0
                );
            }
            if report.errors > 0 || (deny_warnings && report.warnings > 0) {
                Ok(ExitCode::from(1))
            } else {
                Ok(ExitCode::SUCCESS)
            }
        }

        Commands::InspectWasm { file, json } => {
            let report = wasm_inspect::inspect_wasm_file(&file)?;
            if json {
                println!(
                    "{}",
                    serde_json::to_string_pretty(&report).unwrap_or_default()
                );
            } else {
                wasm_inspect::print_report(&report);
            }
            Ok(ExitCode::SUCCESS)
        }

        Commands::Diff {
            old,
            new,
            out,
            quality,
            json,
        } => {
            let out_dir = out.unwrap_or_else(|| new.clone());
            let report = delta::diff_stages(&old, &new, &out_dir, quality)?;
            if json {
                println!(
                    "{}",
                    serde_json::to_string_pretty(&report).unwrap_or_default()
                );
            } else {
                let target_mb = report.total_target_wire_bytes as f64 / (1024.0 * 1024.0);
                let patch_mb = report.total_patch_wire_bytes as f64 / (1024.0 * 1024.0);
                let saved_pct = if report.total_target_wire_bytes > 0 {
                    (1.0 - (report.total_patch_wire_bytes as f64 / report.total_target_wire_bytes as f64)) * 100.0
                } else {
                    0.0
                };
                println!(
                    "wasmforge-cli diff: created {} delta patches (unchanged={}, skipped={}) | wire {:.2} MiB -> {:.2} MiB (-{:.1}%)",
                    report.patches_created,
                    report.skipped_unchanged,
                    report.skipped_not_smaller,
                    target_mb,
                    patch_mb,
                    saved_pct
                );
            }
            Ok(ExitCode::SUCCESS)
        }

        Commands::Patch { base, patch, out } => {
            let base_bytes = fs::read(&base).map_err(|e| format!("read {}: {e}", base.display()))?;
            let patch_bytes = fs::read(&patch).map_err(|e| format!("read {}: {e}", patch.display()))?;
            let rebuilt = delta::apply_delta(&base_bytes, &patch_bytes)?;
            util::atomic_write(&out, &rebuilt)
                .map_err(|e| format!("write {}: {e}", out.display()))?;
            println!(
                "wasmforge-cli patch: reconstructed {} ({} bytes, SHA-1 verified)",
                out.display(),
                rebuilt.len()
            );
            Ok(ExitCode::SUCCESS)
        }

        Commands::Relayout {
            stage,
            trace,
            out,
            json,
        } => {
            let report = relayout::relayout_stage(&stage, trace.as_deref(), &out)?;
            if json {
                println!(
                    "{}",
                    serde_json::to_string_pretty(&report).unwrap_or_default()
                );
            } else {
                for c in &report.containers {
                    if let Some(ref reason) = c.skipped_reason {
                        println!("  skip {}: {}", c.container, reason);
                    } else {
                        println!(
                            "  relaid {}: {}/{} hot blocks moved to offset 0 ({:.2}/{:.2} MiB)",
                            c.container,
                            c.hot_blocks,
                            c.total_blocks,
                            c.hot_bytes as f64 / (1024.0 * 1024.0),
                            c.total_bytes as f64 / (1024.0 * 1024.0)
                        );
                    }
                }
                println!(
                    "wasmforge-cli relayout: {}/{} containers relaid into {} (pass -WasmRelayoutDir=\"{}\")",
                    report.containers_relaid,
                    report.containers_processed,
                    report.out_dir,
                    report.out_dir
                );
            }
            Ok(ExitCode::SUCCESS)
        }

        Commands::Symbolicate {
            symbols,
            trace,
            json,
        } => {
            use std::io::Read;
            let map = symbolicate::load_symbols(&symbols)?;
            let trace_text = match trace {
                Some(p) => fs::read_to_string(&p)
                    .map_err(|e| format!("read trace {}: {e}", p.display()))?,
                None => {
                    let mut buf = String::new();
                    std::io::stdin()
                        .read_to_string(&mut buf)
                        .map_err(|e| format!("read stdin: {e}"))?;
                    buf
                }
            };
            let report = symbolicate::symbolicate_trace(&trace_text, &map);
            if json {
                println!(
                    "{}",
                    serde_json::to_string_pretty(&report).unwrap_or_default()
                );
            } else {
                if report.build_id_mismatch {
                    eprintln!(
                        "WARNING: Build ID mismatch (symbols={:?}, trace={:?})",
                        report.symbol_build_id, report.trace_build_id
                    );
                }
                for line in &report.lines {
                    println!("{line}");
                }
            }
            Ok(ExitCode::SUCCESS)
        }

        Commands::XinchuangAudit { stage, json } => {
            let report = xinchuang::audit_xinchuang(&stage)?;
            if json {
                println!(
                    "{}",
                    serde_json::to_string_pretty(&report).unwrap_or_default()
                );
            } else {
                xinchuang::print_report(&report);
            }
            Ok(if report.score >= 55 {
                ExitCode::SUCCESS
            } else {
                ExitCode::from(1)
            })
        }
    }
}
