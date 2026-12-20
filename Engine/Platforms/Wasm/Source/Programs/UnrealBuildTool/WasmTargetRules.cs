// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Wasm-specific target settings (TargetRules.WasmPlatform).

using EpicGames.Core;

namespace UnrealBuildTool
{
	/// <summary>
	/// Wasm-specific target settings
	/// </summary>
	public class WasmTargetRules
	{
		/// <summary>Keep the wasm64 code but lower it to 32-bit memory at link (-sMEMORY64=2), so browsers without Memory64
		/// (Safari, iOS) run the build. The heap is capped at 4 GB. On by default; -NoWasmLowerMemory64 on the UBT command line
		/// links real Memory64 (Chrome and Firefox only)</summary>
		[CommandLine("-WasmLowerMemory64", Value = "true")]
		[CommandLine("-NoWasmLowerMemory64", Value = "false")]
		public bool bLowerMemory64 = true;

		/// <summary>Initial wasm heap in MB. The heap grows past it as needed (up to MaximumMemoryMB), so this is a starting size,
		/// not a limit. 512 rather than 1024: on an iPhone, where the tab gets one ~1.95 GB budget for CPU and GPU memory together,
		/// Lyra died in the menu with 1024 and played a match with 512 (Lyra's heap tops out at about 500 MB on the mobile tier).
		/// 256 made the heap grow during the first map load, and a shader read then failed</summary>
		[CommandLine("-WasmInitialMemoryMB=")]
		public int InitialMemoryMB = 512;

		/// <summary>Maximum wasm heap in MB. Lowered Memory64 (-WasmLowerMemory64) caps at 4096 MB;
		/// native Memory64 (-NoWasmLowerMemory64) supports large heaps up to 16384 MB on compatible desktop browsers.</summary>
		[CommandLine("-WasmMaximumMemoryMB=")]
		public int MaximumMemoryMB = 4096;

		/// <summary>Main (game) thread stack in KB</summary>
		public int StackSizeKB = 4096;

		/// <summary>Default stack of other pthreads in KB</summary>
		public int DefaultPthreadStackKB = 1024;

		/// <summary>The pthread pool size expression (JavaScript, evaluated at start-up). A large game starts about 51 pthreads
		/// (2x the task-graph workers, which Wasm creates up front, plus about 28 fixed threads); each one past the pool waits
		/// serially for a new Worker to load. Lyra's threads peaked at W+21 with sound (W+18 without) at 4-16 cores, all started
		/// before READY (measured, with two of them WasmFS fetch threads, which now run on the page's IO worker:
		/// WasmIoWorker.h), and the task graph's standby workers (-oversubscriptionratio above 1) add 2-3 later, so W+27 covers them;
		/// each idle pool Worker costs about 20 MiB of renderer memory in Chrome (and a pool below the peak costs 0.4-1 s of READY).
		/// iOS gets 1 (the engine's pthread): the pool loads before main, every Worker holds its own instance of the module there
		/// (WebKit: a copy of its function table each), the page runs the engine with -nothreading (wasm-loader.js), and its file
		/// reads run on the page's IO worker, a plain Worker with no instance. With ?threads=1 iOS gets 3 and starts more on demand.
		/// The page's audio thread (wasm-profile.js audioThread: -WebAudioThread, one pthread rendering sound) adds one to iOS's 1.
		/// Android gets 24: the page runs both mobile tiers there with 2 task-graph workers (wasm-compat.js: -WebWorkerThreads=2),
		/// and Lyra peaked at 22 pthreads with sound on the deferred tier (21 on forward), all started by ready, so 24 is the peak
		/// plus 2. Each idle pool Worker holds about 30 MB of renderer memory (its own instance of the module), and W+33 made 37 at
		/// 8 cores and 45 at 16. A project that starts more pthreads on Android sets its own pool (AndroidPthreadPoolSize).
		/// An Android device on the desktop tier starts its threads past the pool one Worker load at a time. The page's choice comes
		/// first, window.ueProfile.poolSize: a device profile's (Build/Template/wasm-profile.js, the page's ue-profile-[class] meta,
		/// content "pool=N"), else the threading settings' (wasm-compat.js threading(): the class's ue-pool-[class] override, 1 on a
		/// class set single-threaded off iOS (plus 1 for the audio thread and 1 for the OPFS proxy thread where Saved is on OPFS),
		/// 3 on an iOS set threaded); without one the rules above apply (bracket names: the
		/// closure pass keeps them). The page's value is used only when it is a whole number from 1 to 128 (the pool is made by
		/// counting it down, so a negative or fractional size would make Workers until the tab dies), and a value that cannot be
		/// read or converted counts as none; otherwise the rules apply</summary>
		[CommandLine("-WasmPthreadPoolSize=")]
		public string PthreadPoolSize = "((()=>{try{return((n)=>Number.isInteger(n)&&n>=1&&n<=128?n:0)(Number((globalThis['ueProfile']||{})['poolSize']))}catch(e){return 0}})()||((/iPhone|iPad|iPod/.test(navigator.userAgent)||(/Macintosh/.test(navigator.userAgent)&&navigator.maxTouchPoints>1))?(/[?&]threads=1(?![^&])/.test(location.search)?3:1+((globalThis['ueProfile']||{})['audioThread']?1:0)):/Android/.test(navigator.userAgent)?24:Math.max(2,Math.min(navigator.hardwareConcurrency-4,12))+27))";

		/// <summary>Emscripten's allocator (-sMALLOC=): mimalloc, or dlmalloc (mimalloc grew wasm memory from
		/// 1.07 to 2.89 GB during the load and kept it, dlmalloc stayed at 1 GiB at equal speed; emmalloc by default
		/// (a three-cycle soak peaked at 1.19 GB against mimalloc's 3.48 GB)). Read by the link and by Core's memory statistics (WASM_MALLOC_NAME); the engine's precompiled Core (installed, or -UsePrecompiled in a shared build environment) is compiled for the default, so UBT refuses dlmalloc, none and names Emscripten lacks there (with bOverrideBuildEnvironment it only warns about dlmalloc and none), and with an installed engine a target may set only the default unless it sets bOverrideBuildEnvironment (Engine/Platforms/Wasm/Docs/README.md, section 2). Set from a target, or -WasmMalloc=dlmalloc on the UBT command line</summary>
		[CommandLine("-WasmMalloc=")]
		[RequiresUniqueBuildEnvironment]
		public string Malloc = "emmalloc";

		/// <summary>Compile with WebAssembly SIMD (-msimd128)</summary>
		[RequiresUniqueBuildEnvironment]
		public bool bSimd128 = true;

		/// <summary>Opt-in WebAssembly Relaxed SIMD (-mrelaxed-simd, requires bSimd128). Default false for compatibility with older Chromium/LoongArch64/Safari engines.</summary>
		[CommandLine("-WasmRelaxedSimd")]
		[CommandLine("-NoWasmRelaxedSimd", Value = "false")]
		[ConfigFile(ConfigHierarchyType.Engine, "/Script/WasmTargetPlatform.WasmTargetSettings", "bUseWasmRelaxedSimd")]
		[RequiresUniqueBuildEnvironment]
		public bool bRelaxedSimd = false;

		/// <summary>Emulate SSE through Emscripten's headers (-msse4.1, needs bSimd128): UE's SSE vector math
		/// (WASM_SSE_EMULATION, PLATFORM_ENABLE_VECTORINTRINSICS); its scalar fallback lacks functions Chaos and VectorVM use</summary>
		[RequiresUniqueBuildEnvironment]
		public bool bSseEmulation = true;

		/// <summary>Link for Node as well as the browser, and exit the runtime when main returns (smoke programs)</summary>
		public bool bNodeSmoke = false;

		/// <summary>Write DWARF to a separate file (-gseparate-dwarf)</summary>
		[CommandLine("-WasmSeparateDwarf")]
		public bool bSeparateDwarf = false;

		/// <summary>UE 5.9: write the crash backend's Breakpad symbols at build time: &lt;Game&gt;.wasm.psym beside the .js, from the
		/// linked .wasm (the file that ships: staging copies it unchanged) and its symbol map (Build/Tools/deploy/wasm_psym.py,
		/// Docs/CrashReporting.md). A build product (a symbol file), so an installed engine's UnrealGame carries its .psym, and UAT
		/// stages it into the debug folder. Function records only (bPsymLines adds lines): a post-build step of seconds (Lyra
		/// Development: 7 to 14 s). Default: on build machines only (IsBuildMachine=1, Unreal.IsBuildMachine), so local links stay
		/// as fast as without it. -WasmPsym or -NoWasmPsym on the UBT command line, bWritePsym in the Wasm engine ini's
		/// [WasmCrashSymbols] section (its own: saving Project Settings rewrites the settings' section; a project's Platforms/Wasm/Config/WasmEngine.ini, or the engine's for an
		/// installed engine's UnrealGame), or WasmPlatform.bWritePsym in the Target.cs</summary>
		[CommandLine("-WasmPsym", Value = "true")]
		[CommandLine("-NoWasmPsym", Value = "false")]
		[ConfigFile(ConfigHierarchyType.Engine, "WasmCrashSymbols", "bWritePsym")]
		public bool bWritePsym = UnrealBuildBase.Unreal.IsBuildMachine();

		/// <summary>UE 5.9: line records in the crash backend's Breakpad symbols (&lt;Game&gt;.wasm.psym, which it also writes:
		/// Docs/CrashReporting.md). Default: on build machines only (IsBuildMachine=1, Unreal.IsBuildMachine), as bWritePsym, so a
		/// build machine's crash symbols name lines; off for local builds. Without it the .psym names the functions
		/// only, from the symbol map, and the build is as without crash symbols. With it, the compiles add -gline-tables-only
		/// (DWARF 4, no code change), the link writes the DWARF to &lt;Game&gt;.wasm.debug.wasm (em++ -gseparate-dwarf) and then gives
		/// the shipped .wasm the code bytes the link without DWARF writes (Build/Link/dwarf_post_link.py); Lyra Development's link
		/// goes from 29 s to 199 s. Only in a link that runs
		/// no Binaryen optimizer (-O1, with or without -WasmDFE: Development, DebugGame and Debug by default), where Binaryen keeps
		/// the DWARF valid at no cost to the code; an optimizing link (Shipping and Test, -O3) ignores it, since Binaryen would
		/// then optimize less. -WasmPsymLines or -NoWasmPsymLines on the UBT command line, bPsymLines in [WasmCrashSymbols], or
		/// WasmPlatform.bPsymLines in the Target.cs, each over the default</summary>
		[CommandLine("-WasmPsymLines", Value = "true")]
		[CommandLine("-NoWasmPsymLines", Value = "false")]
		[ConfigFile(ConfigHierarchyType.Engine, "WasmCrashSymbols", "bPsymLines")]
		[RequiresUniqueBuildEnvironment]
		public bool bPsymLines = UnrealBuildBase.Unreal.IsBuildMachine();

		/// <summary>UE 5.9: keep the wasm name section (em++ --profiling-funcs), so a trap's or an abort's stack in the browser
		/// and in Node names its functions in every configuration. Code is unchanged; the wasm grows by the names (WasmRuntimeTest
		/// Development: a 3.47 MB name section in a 16.15 MB wasm, before Brotli). Default false; -WasmKeepNames on the UBT command line</summary>
		[CommandLine("-WasmKeepNames")]
		public bool bKeepNames = false;

		/// <summary>UE 5.9: keep the build machine's source paths in __FILE__ and debug info. By default every configuration
		/// maps the engine, project and emsdk folders to /Engine, /Project and /emsdk (-ffile-prefix-map), so no stage carries an
		/// absolute path (the release scan); -WasmSeparateDwarf keeps them too outside Shipping and Test, so a debugger finds the sources. Default
		/// false; -WasmKeepSourcePaths on the UBT command line</summary>
		[CommandLine("-WasmKeepSourcePaths")]
		public bool bKeepSourcePaths = false;

		/// <summary>Keep automation tests (WITH_DEV_AUTOMATION_TESTS) in the build, for EngineTest's functional tests in the
		/// browser. Off by default: the browser build has no automation tests otherwise. ResetTarget runs
		/// before a target's constructor, so a target that sets this also clears bForceDisableAutomationTests itself</summary>
		[CommandLine("-WasmAutomationTests")]
		public bool bAutomationTests = false;

		/// <summary>Build ICU into the web target (UE_ENABLE_ICU): named cultures, so -culture=, the browser language and a game's
		/// language setting apply with their translations; locale-aware number, date and plural rules; ICU's line breaking (CJK) and
		/// bidirectional text; ICU's regular expressions. About 0.8 MB more wasm to download (Brotli), plus the ICU data its stage
		/// carries (Engine/Content/Internationalization, the project's InternationalizationPreset). Off by default: the invariant culture,
		/// the engine's own formatting and the browser's RegExp, with no ICU code or data in the download. On the web this decides
		/// bCompileICU, whatever a target or a BuildSettings config sets it to; programs never get ICU. Needs an engine built from
		/// source (without -UsePrecompiled): UBT refuses a game whose ICU choice differs from the precompiled Core it links, whatever
		/// bOverrideBuildEnvironment says (every installed engine so far has no ICU). Pass -WasmICU on the UBT command line, or set
		/// it in a target's constructor inside a Wasm platform check (unguarded, other platforms' shared builds see a changed
		/// setting; with an installed engine built with -WasmICU, a Target.cs value also needs bOverrideBuildEnvironment). A
		/// UniqueIfNeeded target that changes it in its constructor gets a unique build environment. On the web, a target's own
		/// bCompileICU is ignored, with a warning when its constructor sets one the decision overrides</summary>
		[CommandLine("-WasmICU")]
		[RequiresUniqueBuildEnvironment]
		public bool bICU = false;

		/// <summary>The bCompileICU value the platform's ResetTarget wrote before the target's constructor, so ValidateTarget can tell
		/// a constructor's own bCompileICU from it (UEBuildWasm.cs). Not a setting</summary>
		internal bool bCompileICUAtReset = false;

		/// <summary>Non-Shipping links merge identical functions (Binaryen
		/// --duplicate-function-elimination), so a large game stays under the browser's 1,000,000-function limit at -O1, and its
		/// code is smaller: Lyra Development 258.6 -> 209.8 MB of wasm, and in Chrome 170-190 MB less renderer memory on the mobile
		/// tier (Shipping's -O3 link runs the pass already). On by default; -NoWASMDFE turns it off (-WASMDFE still accepted)</summary>
		[CommandLine("-WASMDFE")]
		[CommandLine("-NoWASMDFE", Value = "false")]
		public bool bDuplicateFunctionElimination = true;

		/// <summary>Compile modules at -Oz/-Os when their OptimizationLevel asks for size
		/// (OptimizeForSizeModules, -OptimizationLevel=Size). Opt-in (default false: the default -O3/-O2 everywhere); -WasmSizeOpt
		/// or Project Settings -> Platforms -> Wasm -> WasmForge -> Optimize Wasm Binary For Size.</summary>
		[CommandLine("-WasmSizeOpt")]
		[ConfigFile(ConfigHierarchyType.Engine, "/Script/WasmTargetPlatform.WasmTargetSettings", "bOptimizeWasmForSize")]
		[RequiresUniqueBuildEnvironment]
		public bool bHonorSizeOptimization = false;

		/// <summary>em++'s optimization level at link, which sets Binaryen's wasm-opt passes. Empty
		/// keeps the default (-O3 when the C++ configuration is Shipping, which Test also is; -O1 otherwise); -O1, -O2, -O3, -Os or
		/// -Oz override it. -WasmLinkOpt=-Oz on the UBT command line</summary>
		[CommandLine("-WasmLinkOpt=")]
		public string LinkOptimization = "";

		/// <summary>Link-time optimization, empty for none (default), "thin" or "full". Links of a
		/// large game take far longer; measure frame time before keeping it. -WASMLTO=thin on the UBT command line
		/// or Project Settings -> Platforms -> Wasm -> WasmForge -> Wasm Link-Time Optimization.</summary>
		[CommandLine("-WASMLTO=")]
		[ConfigFile(ConfigHierarchyType.Engine, "/Script/WasmTargetPlatform.WasmTargetSettings", "WasmLtoMode")]
		[RequiresUniqueBuildEnvironment]
		public string LTO = "";

		/// <summary>Opt-in native WebAssembly exception handling (-fwasm-exceptions) and Wasm longjmp (-sSUPPORT_LONGJMP=wasm).
		/// Requires matching Wasm EH builds of FreeType2 and libPNG in Engine/Platforms/Wasm/Intermediate/ThirdParty/wasm-eh/
		/// (build with: python Engine/Platforms/Wasm/Build/BuildThirdParty.py FreeType2WasmEH libPNGWasmEH).</summary>
		[CommandLine("-WasmExceptions")]
		[ConfigFile(ConfigHierarchyType.Engine, "/Script/WasmTargetPlatform.WasmTargetSettings", "bUseWasmExceptions")]
		[RequiresUniqueBuildEnvironment]
		public bool bUseWasmExceptions = false;

		/// <summary>Opt-in lower-memory link mode: strips DWARF debug info in wasm-ld (-Wl,--strip-debug) before Binaryen
		/// runs and omits separate DWARF sidecars while keeping Development assertions intact. Useful on memory-constrained
		/// Windows hosts; combine with BINARYEN_CORES to cap Binaryen worker memory.</summary>
		[CommandLine("-WasmStripLinkDebugInfo")]
		[ConfigFile(ConfigHierarchyType.Engine, "/Script/WasmTargetPlatform.WasmTargetSettings", "bStripLinkDebugInfo")]
		public bool bStripLinkDebugInfo = false;

		/// <summary>WasmForge one-click Instant-Play packaging preset: Custom (default), InstantPlayBalanced, or InstantPlayLossless.
		/// On Test/Shipping targets, non-Custom presets automatically activate -WasmSizeOpt and ThinLTO unless explicitly overridden.</summary>
		[CommandLine("-WasmInstantPlayPreset=")]
		[ConfigFile(ConfigHierarchyType.Engine, "/Script/WasmTargetPlatform.WasmTargetSettings", "InstantPlayPreset")]
		public string InstantPlayPreset = "Custom";

		/// <summary>Normalizes InstantPlayPreset enum/config values to "custom", "balanced", or "lossless".</summary>
		internal static string NormalizeInstantPlayPreset(string Value)
		{
			if (string.IsNullOrWhiteSpace(Value))
			{
				return "custom";
			}
			string Trimmed = Value.Trim();
			int ScopeIdx = Trimmed.LastIndexOf("::", System.StringComparison.Ordinal);
			if (ScopeIdx >= 0)
			{
				Trimmed = Trimmed.Substring(ScopeIdx + 2);
			}
			if (Trimmed.Equals("InstantPlayBalanced", System.StringComparison.OrdinalIgnoreCase)
				|| Trimmed.Equals("Balanced", System.StringComparison.OrdinalIgnoreCase)
				|| Trimmed == "1")
			{
				return "balanced";
			}
			if (Trimmed.Equals("InstantPlayLossless", System.StringComparison.OrdinalIgnoreCase)
				|| Trimmed.Equals("Lossless", System.StringComparison.OrdinalIgnoreCase)
				|| Trimmed == "2")
			{
				return "lossless";
			}
			return "custom";
		}

		/// <summary>Returns true when an Instant-Play packaging preset (Balanced or Lossless) is active.</summary>
		internal static bool IsInstantPlayPreset(string Value)
		{
			string Normalized = NormalizeInstantPlayPreset(Value);
			return Normalized == "balanced" || Normalized == "lossless";
		}

		/// <summary>Normalizes WasmLtoMode enum/config values (e.g. None, Thin, Full) to "", "thin", or "full".</summary>
		internal static string NormalizeLtoMode(string Value)
		{
			if (string.IsNullOrWhiteSpace(Value))
			{
				return "";
			}
			string Trimmed = Value.Trim();
			int ScopeIdx = Trimmed.LastIndexOf("::", System.StringComparison.Ordinal);
			if (ScopeIdx >= 0)
			{
				Trimmed = Trimmed.Substring(ScopeIdx + 2);
			}
			if (Trimmed.Equals("None", System.StringComparison.OrdinalIgnoreCase)
				|| Trimmed.Equals("Off", System.StringComparison.OrdinalIgnoreCase)
				|| Trimmed == "0")
			{
				return "";
			}
			if (Trimmed.Equals("Thin", System.StringComparison.OrdinalIgnoreCase) || Trimmed == "1")
			{
				return "thin";
			}
			if (Trimmed.Equals("Full", System.StringComparison.OrdinalIgnoreCase) || Trimmed == "2")
			{
				return "full";
			}
			return Trimmed;
		}

		/// <summary>Opt-in Low-Level Memory Tracker (LLM) for WebAssembly profiling (-llm / -llmcsv / memreport).
		/// Off by default (PLATFORM_SUPPORTS_LLM=0) so standard builds incur zero allocation-tracking overhead.
		/// Pass -WasmLLM on the UBT command line to define PLATFORM_SUPPORTS_LLM=1 and LLM_ENABLED_IN_CONFIG=1.</summary>
		[CommandLine("-WasmLLM")]
		[CommandLine("-NoWasmLLM", Value = "false")]
		[RequiresUniqueBuildEnvironment]
		public bool bEnableLLM = false;

		/// <summary>Opt-in dual-architecture link: from the same compiled object files, link both a native Memory64 binary
		/// (&lt;Target&gt;.wasm64.js/.wasm, -sMEMORY64=1) and a 32-bit lowered Memory64 sibling (&lt;Target&gt;.wasm32.js/.wasm,
		/// -sMEMORY64=2 with heap capped at 4096 MB) alongside the primary executable so the page loader can automatically serve
		/// native Memory64 on capable desktop browsers and fall back to lowered wasm32 on Safari/iOS/older browsers.
		/// Off by default so standard single-bundle links remain unchanged.</summary>
		[CommandLine("-WasmDualArch")]
		[CommandLine("-NoWasmDualArch", Value = "false")]
		public bool bDualArchWasm = false;

		/// <summary>Extra compiler arguments (for size: -fc++-static-destructors=thread-local drops the exit-time destructor
		/// registrations of globals; measure first)</summary>
		[RequiresUniqueBuildEnvironment]
		public string ExtraCompileArgs = "";

		/// <summary>Extra linker (em++) arguments</summary>
		public string ExtraLinkArgs = "";
	}

	/// <summary>
	/// Read-only wrapper for Wasm-specific target settings
	/// </summary>
	public class ReadOnlyWasmTargetRules
	{
		readonly WasmTargetRules Inner;

		/// <summary>Constructor</summary>
		public ReadOnlyWasmTargetRules(WasmTargetRules Inner)
		{
			this.Inner = Inner;
		}

#pragma warning disable CS1591
		public bool bLowerMemory64 => Inner.bLowerMemory64;
		public int InitialMemoryMB => Inner.InitialMemoryMB;
		public int MaximumMemoryMB => Inner.MaximumMemoryMB;
		public int StackSizeKB => Inner.StackSizeKB;
		public int DefaultPthreadStackKB => Inner.DefaultPthreadStackKB;
		public string PthreadPoolSize => Inner.PthreadPoolSize;
		public string Malloc => Inner.Malloc;
		public bool bSimd128 => Inner.bSimd128;
		public bool bRelaxedSimd => Inner.bRelaxedSimd;
		public bool bSseEmulation => Inner.bSseEmulation;
		public bool bNodeSmoke => Inner.bNodeSmoke;
		public bool bSeparateDwarf => Inner.bSeparateDwarf;
		public bool bWritePsym => Inner.bWritePsym;
		public bool bPsymLines => Inner.bPsymLines;
		public bool bKeepNames => Inner.bKeepNames;
		public bool bKeepSourcePaths => Inner.bKeepSourcePaths;
		public bool bAutomationTests => Inner.bAutomationTests;
		public bool bICU => Inner.bICU;
		public bool bDuplicateFunctionElimination => Inner.bDuplicateFunctionElimination;
		public bool bHonorSizeOptimization => Inner.bHonorSizeOptimization;
		public string LinkOptimization => Inner.LinkOptimization;
		public string LTO => WasmTargetRules.NormalizeLtoMode(Inner.LTO);
		public string InstantPlayPreset => WasmTargetRules.NormalizeInstantPlayPreset(Inner.InstantPlayPreset);
		public bool bUseWasmExceptions => Inner.bUseWasmExceptions;
		public bool bStripLinkDebugInfo => Inner.bStripLinkDebugInfo;
		public bool bEnableLLM => Inner.bEnableLLM;
		public bool bDualArchWasm => Inner.bDualArchWasm;
		public string ExtraCompileArgs => Inner.ExtraCompileArgs;
		public string ExtraLinkArgs => Inner.ExtraLinkArgs;
#pragma warning restore CS1591
	}

	public abstract partial class TargetRules
	{
		/// <summary>
		/// Wasm-specific target settings.
		/// </summary>
		[ConfigSubObject]
		public WasmTargetRules WasmPlatform { get; init; } = new();
	}

	public partial class ReadOnlyTargetRules
	{
		/// <summary>
		/// Wasm-specific target settings.
		/// </summary>
		public ReadOnlyWasmTargetRules WasmPlatform => new(Inner.WasmPlatform);
	}
}
