// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// The Emscripten SDK for Wasm. The installed version comes from
// <emsdk>/upstream/emscripten/emscripten-version.txt; the valid range is Engine/Platforms/Wasm/Config/Wasm_SDK.json.
// No machine path. The emsdk root is WASM_EMSDK_ROOT, else EMSDK, else the AutoSDK folder
// $(UE_SDKS_ROOT)/Host<OS>/Wasm/<MainVersion> (UEBuildPlatformSDK's AutoSDK naming); when none holds an emsdk, the SDK is invalid
// and UBT says how to get one.
// Two AutoSDK layouts are accepted: the emsdk is the version folder itself, or the emsdk is its Emscripten subfolder.
// When the version folder has a setup hook (setup.bat/setup.sh) and no emsdk is named by WASM_EMSDK_ROOT or EMSDK, the
// standard AutoSDK flow runs the hook and loads the OutputEnvVars.txt it writes (WASM_EMSDK_ROOT or EMSDK); without a hook
// the folder is probed directly, the version folder first, then the Emscripten subfolder.
// Off Windows, a process that builds or stages Wasm also gets the emsdk variables the toolchain sets (EMSDK, EM_CONFIG,
// EMCC_SKIP_SANITY_CHECK, EMSDK_NODE, EMSDK_PYTHON; not PATH) once the SDK is validated, before BuildMode creates the UBA executor:
// UBA's POSIX session copies the environment when it is created, so variables set later never reach the actions it runs.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using EpicGames.Core;
using Microsoft.Extensions.Logging;
using UnrealBuildBase;

namespace UnrealBuildTool
{
	class WasmPlatformSDK : UEBuildPlatformSDK
	{
		public WasmPlatformSDK(ILogger Logger)
			: base(Logger)
		{
		}

		/// <summary>
		/// The emsdk folder (holds upstream/, node/, python/ and .emscripten)
		/// </summary>
		public static DirectoryReference GetEmsdkRoot()
		{
			string Source = "WASM_EMSDK_ROOT";
			string? Root = Environment.GetEnvironmentVariable("WASM_EMSDK_ROOT");
			if (String.IsNullOrWhiteSpace(Root))
			{
				Source = "EMSDK";
				Root = Environment.GetEnvironmentVariable("EMSDK");
			}
			if (String.IsNullOrWhiteSpace(Root))
			{
				Source = "AutoSDK folder";
				Root = GetAutoSdkEmsdkRoot();
			}
			DirectoryReference Result = new DirectoryReference(String.IsNullOrWhiteSpace(Root) ? Path.Combine(Unreal.EngineDirectory.FullName, "Platforms", "Wasm", "NoEmsdk") : Root.Trim());
			LogEmsdkRootOnce(Result, String.IsNullOrWhiteSpace(Root) ? "none found" : Source);
			return Result;
		}

		/// <summary>The subfolder that holds the emsdk in the AutoSDK layout with a setup hook beside the emsdk</summary>
		const string AutoSdkEmsdkSubfolder = "Emscripten";

		/// <summary>The registered Wasm SDK, whose Wasm_SDK.json and AutoSDK naming the static helpers here use</summary>
		static WasmPlatformSDK Current => GetSDKForPlatformOrMakeTemp<WasmPlatformSDK>(UnrealTargetPlatform.Wasm.ToString())!;

		/// <summary>Wasm_SDK.json's MainVersion, or null when the config is not loaded (Wasm not enabled on this host)</summary>
		static string? GetMainVersionOrNull() => Current.bIsSdkAllowedOnHost ? Current.GetMainVersion() : null;

		/// <summary>
		/// $(UE_SDKS_ROOT)/Host(host)/(AutoSDK platform name)/(AutoSDK folder of MainVersion), as UEBuildPlatformSDK names it, or null
		/// when UE_SDKS_ROOT is not set or Wasm is not enabled on this host
		/// </summary>
		static string? GetAutoSdkVersionDir()
		{
			WasmPlatformSDK SDK = Current;
			if (!SDK.bIsSdkAllowedOnHost || !TryGetHostPlatformAutoSDKDir(out DirectoryReference? HostDir))
			{
				return null;
			}
			return Path.Combine(HostDir.FullName, SDK.GetAutoSDKPlatformName(), SDK.GetAutoSDKDirectoryForMainVersion());
		}

		/// <summary>
		/// The emsdk in the AutoSDK version folder, else null. The version folder itself is preferred when it holds an emsdk;
		/// otherwise its Emscripten subfolder.
		/// </summary>
		static string? GetAutoSdkEmsdkRoot()
		{
			string? VersionDir = GetAutoSdkVersionDir();
			if (VersionDir == null)
			{
				return null;
			}
			if (File.Exists(Path.Combine(VersionDir, ".emscripten")))
			{
				return VersionDir;
			}
			string SubfolderDir = Path.Combine(VersionDir, AutoSdkEmsdkSubfolder);
			return File.Exists(Path.Combine(SubfolderDir, ".emscripten")) ? SubfolderDir : null;
		}

		/// <summary>
		/// True when the AutoSDK version folder has the setup hook the AutoSDK system runs (GetHookExecutableName: setup.bat on Windows,
		/// setup.sh elsewhere)
		/// </summary>
		static bool AutoSdkHasSetupHook()
		{
			string? VersionDir = GetAutoSdkVersionDir();
			return VersionDir != null && File.Exists(Path.Combine(VersionDir, Current.GetHookExecutableName(SDKHookType.Install)));
		}

		/// <summary>
		/// True when the AutoSDK emsdk is present but its emscripten cache (EM_CACHE, else upstream/emscripten/cache) has no
		/// installed sysroot. The cache is not part of the AutoSDK files, so it can be missing while the install record says installed.
		/// </summary>
		static bool AutoSdkSysrootMissing()
		{
			string? Root = GetAutoSdkEmsdkRoot();
			if (Root == null)
			{
				return false;
			}
			string? CacheDir = Environment.GetEnvironmentVariable("EM_CACHE");
			CacheDir = String.IsNullOrWhiteSpace(CacheDir) ? Path.Combine(Root, "upstream", "emscripten", "cache") : CacheDir.Trim();
			return !File.Exists(Path.Combine(CacheDir, "sysroot_install.stamp"))
				|| !File.Exists(Path.Combine(CacheDir, "sysroot", "include", "emscripten", "emscripten.h"));
		}

		/// <summary>
		/// Which AutoSDK layout a root is: the version folder itself, its Emscripten subfolder, or not an AutoSDK folder
		/// </summary>
		static string DescribeAutoSdkLayout(DirectoryReference Root)
		{
			string? VersionDir = GetAutoSdkVersionDir();
			if (VersionDir != null)
			{
				DirectoryReference Version = new DirectoryReference(VersionDir);
				if (Root == Version)
				{
					return "AutoSDK layout: emsdk in the version folder";
				}
				if (Root == DirectoryReference.Combine(Version, AutoSdkEmsdkSubfolder))
				{
					return $"AutoSDK layout: emsdk in the {AutoSdkEmsdkSubfolder} subfolder";
				}
			}
			return "not an AutoSDK folder";
		}

		static string? LoggedEmsdkRoot;

		static void LogEmsdkRootOnce(DirectoryReference Root, string Source)
		{
			string Line = $"{Root.FullName} ({Source}; {DescribeAutoSdkLayout(Root)})";
			if (LoggedEmsdkRoot != Line)
			{
				LoggedEmsdkRoot = Line;
				Log.Logger.LogDebug("Wasm emsdk: {Line}", Line);
			}
		}

		/// <summary>
		/// How to get the emsdk, for UBT's error when the SDK is invalid
		/// </summary>
		public static string GetInstallHint()
		{
			string Version = GetMainVersionOrNull() ?? "(Wasm_SDK.json MainVersion)";
			string AutoSdkDir = GetAutoSdkVersionDir()
				?? $"$(UE_SDKS_ROOT)/Host{BuildHostPlatform.Current.Platform}/{UnrealTargetPlatform.Wasm}/{(Current.bIsSdkAllowedOnHost ? Current.GetAutoSDKDirectoryForMainVersion() : Version)}";
			return $"Wasm needs emscripten {Version} (emsdk). Run 'emsdk install {Version}' and 'emsdk activate {Version}', then either "
				+ $"add --permanent to the activate (sets EMSDK for new processes) or set WASM_EMSDK_ROOT to that emsdk folder "
				+ $"(keeps another EMSDK for other projects), and restart the editor. With AutoSDK, place it at {AutoSdkDir} "
				+ $"(or its {AutoSdkEmsdkSubfolder} subfolder) and leave both unset. See Engine/Platforms/Wasm/Docs/GettingStarted.md section 2. "
				+ $"Looked at: {DescribeLookedAt()}";
		}

		/// <summary>
		/// The emsdk folder UBT checked, or, when nothing names one, what it looked for: WASM_EMSDK_ROOT and EMSDK unset, and
		/// UE_SDKS_ROOT unset or its version folder without an emsdk
		/// </summary>
		static string DescribeLookedAt()
		{
			if (!String.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("WASM_EMSDK_ROOT"))
				|| !String.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("EMSDK"))
				|| GetAutoSdkEmsdkRoot() != null)
			{
				return GetEmsdkRoot().FullName;
			}
			string? VersionDir = GetAutoSdkVersionDir();
			return "no emsdk (WASM_EMSDK_ROOT and EMSDK are not set; "
				+ (VersionDir == null ? $"{SDKRootEnvVar} is not set)" : $"no emsdk in {VersionDir} or its {AutoSdkEmsdkSubfolder} subfolder)");
		}

		/// <summary>
		/// Why the AutoSDK folder was not checked: WASM_EMSDK_ROOT or EMSDK, as the user set them, names the emsdk (the platform then
		/// does not take part in the AutoSDK flow, PlatformSupportsAutoSDKs). Null when neither is set, or when the variables
		/// came from the AutoSDK setup hook
		/// </summary>
		public static string? GetAutoSdkSkippedReason()
		{
			if (bUseAutoSdkHook.Value)
			{
				return null;
			}
			string[] SetNames = ManualSdkVariables.Where(x => !String.IsNullOrWhiteSpace(x.Value)).Select(x => x.Name).ToArray();
			return SetNames.Length == 0 ? null : $"{String.Join(" and ", SetNames)} {(SetNames.Length == 1 ? "is" : "are")} set";
		}

		public static DirectoryReference GetEmscriptenDir() => DirectoryReference.Combine(GetEmsdkRoot(), "upstream", "emscripten");
		public static DirectoryReference GetLlvmBinDir() => DirectoryReference.Combine(GetEmsdkRoot(), "upstream", "bin");

		/// <summary>
		/// The folder of the first subfolder of emsdk/node or emsdk/python (the emsdk installs one version of each)
		/// </summary>
		public static DirectoryReference? GetBundledToolDir(string Kind)
		{
			DirectoryReference Parent = DirectoryReference.Combine(GetEmsdkRoot(), Kind);
			if (!DirectoryReference.Exists(Parent))
			{
				return null;
			}
			foreach (DirectoryReference Child in DirectoryReference.EnumerateDirectories(Parent))
			{
				return Child;
			}
			return null;
		}

		/// <summary>
		/// True on hosts where em++ can otherwise end up with python3 from PATH, which may be older than the 3.10 emscripten needs:
		/// the Linux AutoSDK emsdk has no python/ and its setup.sh exports no EMSDK_PYTHON, and a Mac emsdk named only by
		/// WASM_EMSDK_ROOT may have none either (Xcode's python3 is 3.9). A Windows emsdk brings its own Python, and Windows UBA
		/// reads the environment once, when it starts its first process (after the toolchains have set it), so Windows needs neither
		/// the engine-Python fallback nor the early environment.
		/// </summary>
		static bool HostNeedsEmsdkEnvironment => !OperatingSystem.IsWindows();

		/// <summary>
		/// The Python for em++ and embuilder: the emsdk's own, else (off Windows) the engine's. Off Windows an EMSDK_PYTHON already set
		/// is kept (null), so the setup hook, the early environment and the toolchain all leave it as it is.
		/// </summary>
		public static FileReference? GetPythonExe()
		{
			if (HostNeedsEmsdkEnvironment && !String.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("EMSDK_PYTHON")))
			{
				return null;
			}
			DirectoryReference? Bundled = GetBundledToolDir("python");
			if (Bundled != null)
			{
				// Windows emsdk Python is <ver>/python.exe; Mac and Linux are <ver>/bin/python3
				FileReference BundledExe = FileReference.Combine(Bundled, "bin", "python3");
				return FileReference.Exists(BundledExe) ? BundledExe : FileReference.Combine(Bundled, OperatingSystem.IsWindows() ? "python.exe" : "python");
			}
			if (!HostNeedsEmsdkEnvironment)
			{
				return null;
			}
			FileReference EngineExe = Modes.PipEnv.GetHostEnginePythonInterpreter();
			return FileReference.Exists(EngineExe) ? EngineExe : null;
		}

		/// <summary>
		/// The environment em++ needs, the same values WasmToolChain.SetEnvironmentVariables sets: the variables, and the folders
		/// that go first on PATH (emscripten, LLVM, then the Node and Python folders when those are set)
		/// </summary>
		internal static (List<KeyValuePair<string, string>> Variables, List<string> PathAdds) GetEmsdkEnvironment(DirectoryReference Root)
		{
			List<KeyValuePair<string, string>> Variables =
			[
				// '\' is a separator only on Windows; on Linux and Mac it is a character of a folder name
				new("EMSDK", Root.FullName.Replace(Path.DirectorySeparatorChar, '/')),
				new("EM_CONFIG", FileReference.Combine(Root, ".emscripten").FullName),
				// A fresh emsdk's first run prints "shared:INFO: (Emscripten: Running sanity checks)" on stdout, which the toolchain's
				// --cflags query would read as compiler inputs: the checks run once at install instead
				new("EMCC_SKIP_SANITY_CHECK", "1"),
			];
			List<string> PathAdds = [GetEmscriptenDir().FullName, GetLlvmBinDir().FullName];
			DirectoryReference? Node = GetBundledToolDir("node");
			if (Node != null)
			{
				string ExeSuffix = OperatingSystem.IsWindows() ? ".exe" : "";
				FileReference NodeExe = FileReference.Combine(Node, "bin", "node" + ExeSuffix);
				if (!FileReference.Exists(NodeExe))
				{
					NodeExe = FileReference.Combine(Node, "node" + ExeSuffix);
				}
				Variables.Add(new("EMSDK_NODE", NodeExe.FullName));
				PathAdds.Add(NodeExe.Directory.FullName);
			}
			FileReference? PythonExe = GetPythonExe();
			if (PythonExe != null)
			{
				Variables.Add(new("EMSDK_PYTHON", PythonExe.FullName));
				PathAdds.Add(PythonExe.Directory.FullName);
			}
			return (Variables, PathAdds);
		}

		/// <summary>
		/// True when this process builds or stages Wasm: its arguments name the platform (UBT "LyraGame Wasm Development",
		/// -Platform=Wasm, -Target="... Wasm ..."; UAT -platform=Wasm, -targetplatform=Win64+Wasm). The arguments are the command
		/// line plus UBT_EXTRA_ARGS, as UBT reads them, and the lines of any -TargetList=(file), nested lists included.
		/// </summary>
		static bool IsWasmProcess()
		{
			char[] Separators = [' ', '=', '+', ',', ';', '"', '\'', '\t'];
			// a path names a file, not a platform (-Project="Wasm Project.uproject", E:/Wasm/Game.uproject): only a -Target= or
			// -TargetList= value is searched further, below
			bool NamesWasm(string Text)
			{
				int ValueStart = Text.StartsWith('-') ? Text.IndexOf('=', StringComparison.Ordinal) + 1 : 0;
				string Value = Text.Substring(ValueStart).Trim().Trim('"', '\'');
				if (Value.IndexOfAny(['/', '\\']) >= 0 || Value.EndsWith(".uproject", StringComparison.OrdinalIgnoreCase))
				{
					return false;
				}
				return Value.Split(Separators, StringSplitOptions.RemoveEmptyEntries)
					.Any(Word => Word.Equals(UnrealTargetPlatform.Wasm.ToString(), StringComparison.OrdinalIgnoreCase));
			}
			// list files are told apart by case except on Windows (a Mac or Linux volume may be case-sensitive; reading a list
			// twice costs nothing, skipping a distinct one would miss its targets)
			HashSet<string> ListsRead = new(OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal);
			bool Check(IEnumerable<string> Args)
			{
				foreach (string Arg in Args)
				{
					if (NamesWasm(Arg))
					{
						return true;
					}
					// -Target="<arguments>" holds a target's own arguments (-Target="-TargetList=<file> -NoUnity"), split as UBT splits
					// them; any other argument is one argument already (a -TargetList path may contain spaces)
					if (Arg.StartsWith("-Target=", StringComparison.OrdinalIgnoreCase))
					{
						if (Check(CommandLineArguments.Split(Arg.Substring("-Target=".Length).Trim())))
						{
							return true;
						}
						continue;
					}
					// UBT -TargetList=<file>: one target (or further arguments, such as another -TargetList) per line; like UBT, blank lines
					// and lines starting with ';' are skipped
					if (Arg.StartsWith("-TargetList=", StringComparison.OrdinalIgnoreCase))
					{
						string ListFile = Arg.Substring("-TargetList=".Length).Trim().Trim('"');
						try
						{
							if (ListsRead.Add(Path.GetFullPath(ListFile)) && File.Exists(ListFile)
								&& Check(File.ReadLines(ListFile).Select(Line => Line.Trim()).Where(Line => Line.Length > 0 && Line[0] != ';')
								.SelectMany(Line => CommandLineArguments.Split(Line))))
							{
								return true;
							}
						}
						catch (Exception Ex) when (Ex is IOException || Ex is UnauthorizedAccessException || Ex is ArgumentException || Ex is NotSupportedException)
						{
							// unreadable here: the build reports it; the toolchain still sets the environment for plain actions
						}
					}
				}
				return false;
			}
			string? ExtraArgs = Environment.GetEnvironmentVariable("UBT_EXTRA_ARGS");
			return Check(Environment.GetCommandLineArgs().Skip(1)) || (!String.IsNullOrEmpty(ExtraArgs) && Check(CommandLineArguments.Split(ExtraArgs)));
		}

		static bool bSetEmsdkEnvironment = false;

		/// <summary>
		/// Off Windows, sets the emsdk environment on this process once the SDK is validated (the end of ManageAndValidateSDK, which
		/// UEBuildPlatform's constructor runs before BuildMode creates the UBA executor), so actions UBA runs get the environment
		/// WasmToolChain.SetEnvironmentVariables gives the others later. Only in a process that builds or stages Wasm; a user-set
		/// EMSDK_PYTHON is kept, and PATH is not changed here.
		/// </summary>
		void SetEmsdkEnvironment()
		{
			if (bSetEmsdkEnvironment || !HostNeedsEmsdkEnvironment || !IsWasmProcess())
			{
				return;
			}
			DirectoryReference Root = GetEmsdkRoot();
			// No emsdk yet: the toolchain reports it with the install hint, and a later validation in this process (after an SDK
			// install) tries again
			if (!FileReference.Exists(FileReference.Combine(Root, ".emscripten")))
			{
				return;
			}
			bSetEmsdkEnvironment = true;
			(List<KeyValuePair<string, string>> Variables, List<string> PathAdds) = GetEmsdkEnvironment(Root);
			// The variables that describe the emsdk follow the root UBT selected (WASM_EMSDK_ROOT, else EMSDK, else the AutoSDK
			// folder), as the toolchain sets them, so UBA's actions and the others use one emsdk. Only a Python the user chose
			// (EMSDK_PYTHON, which GetPythonExe leaves out off Windows when it is set) is kept
			foreach ((string Name, string Value) in Variables)
			{
				string? Existing = Environment.GetEnvironmentVariable(Name);
				if (!String.IsNullOrEmpty(Existing) && Existing != Value)
				{
					Logger.LogDebug("Wasm: {Name} was {Existing}; set to {Value} for the selected emsdk", Name, Existing, Value);
				}
				Environment.SetEnvironmentVariable(Name, Value);
			}
			// PATH is not changed here: em++ finds Python, Node and LLVM through EMSDK_PYTHON, EMSDK_NODE and EM_CONFIG, and UBT runs em++, clang and llvm-ar by full path
			Logger.LogDebug("Wasm: emsdk environment set before the build executor: {Variables} (PATH unchanged; the toolchain adds {PathAdds})",
				String.Join(", ", Variables.Select(x => $"{x.Key}={Environment.GetEnvironmentVariable(x.Key)}")), String.Join(Path.PathSeparator, PathAdds));
		}

		/// <summary>The last step of ManageAndValidateSDK, after any AutoSDK hook has exported the emsdk location</summary>
		public override SDKStatus PrintSDKInfoAndReturnValidity(LogEventType Verbosity = LogEventType.Console, LogFormatOptions Options = LogFormatOptions.None,
			LogEventType ErrorVerbosity = LogEventType.Error, LogFormatOptions ErrorOptions = LogFormatOptions.None, bool bBriefInvalidSDKWarnings = false)
		{
			SDKStatus Status = base.PrintSDKInfoAndReturnValidity(Verbosity, Options, ErrorVerbosity, ErrorOptions, bBriefInvalidSDKWarnings);
			SetEmsdkEnvironment();
			return Status;
		}

		protected override string? GetInstalledSDKVersion()
		{
			FileReference VersionFile = FileReference.Combine(GetEmscriptenDir(), "emscripten-version.txt");
			if (!FileReference.Exists(VersionFile))
			{
				return null;
			}
			return FileReference.ReadAllText(VersionFile).Trim().Trim('"');
		}

		public override bool TryConvertVersionToInt(string? StringValue, out ulong OutValue, string? Hint)
		{
			OutValue = 0;
			if (String.IsNullOrWhiteSpace(StringValue))
			{
				return false;
			}
			string[] Parts = StringValue.Trim().Trim('"').Split('.');
			if (Parts.Length < 3)
			{
				return false;
			}
			ulong Value = 0;
			foreach (string Part in new[] { Parts[0], Parts[1], Parts[2] })
			{
				if (!UInt64.TryParse(Part, out ulong Number))
				{
					return false;
				}
				Value = Value * 100 + Number;
			}
			OutValue = Value;
			return true;
		}

		/// <summary>
		/// The web platform's devices are browsers (WasmPlatform.Automation.cs GetDevices). A browser has nothing for Turnkey to
		/// install or update, and the page checks what the browser it runs in can do at run time (Build/Template/wasm-compat.js),
		/// so the platform declares no device software range: a device is valid whatever version it reports, or none (a default
		/// browser that cannot be identified), no version is converted, and VerifySdk -UpdateIfNeeded finds nothing to update.
		/// Only a forced update (-ForceDeviceInstall, the editor's Force Update Device) looks for software to flash, and it fails
		/// as it does for any device without a flash source. The emsdk's version range is Wasm_SDK.json, read by
		/// TryConvertVersionToInt (three parts)
		/// </summary>
		/// <returns>An empty collection: no device software range</returns>
		protected override SoftwareCollection GetValidSoftwareVersions()
		{
			return new SoftwareCollection(this);
		}

		/// <summary>
		/// Any browser version is valid (GetValidSoftwareVersions): Turnkey's device listing and its flash matching ask this directly,
		/// also with versions of two parts ("160.0"), which the emsdk version format (TryConvertVersionToInt: three parts) does not read
		/// </summary>
		/// <param name="version">The version a device reports, such as "160.0"</param>
		/// <param name="deviceType">The device's type, such as "Browser"</param>
		/// <param name="versionInfo">The range to check against (none: the platform declares none)</param>
		/// <returns>True for every version</returns>
		protected override bool IsSoftwareVersionValidInternal(string? version, string? deviceType, SDKDescriptor? versionInfo)
		{
			return true;
		}

		/// <summary>
		/// True when the AutoSDK flow sets up the emsdk: the AutoSDK version folder has a setup hook and no emsdk is named by
		/// WASM_EMSDK_ROOT or EMSDK. Decided once, before the AutoSDK flow changes the environment. Otherwise (a local emsdk, or
		/// no hooked AutoSDK folder) the platform does not take part in the AutoSDK flow and writes nothing under UE_SDKS_ROOT.
		/// </summary>
		static readonly Lazy<bool> bUseAutoSdkHook = new Lazy<bool>(() =>
			String.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("WASM_EMSDK_ROOT"))
			&& String.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("EMSDK"))
			&& AutoSdkHasSetupHook());

		bool bCheckedAutoSdkSysroot = false;

		protected override bool PlatformSupportsAutoSDKs()
		{
			if (!bUseAutoSdkHook.Value)
			{
				return false;
			}
			// The AutoSDK flow asks this before it trusts the install record. Without a sysroot every compile fails, so drop
			// the record and the flow runs the setup hook again
			if (!bCheckedAutoSdkSysroot)
			{
				bCheckedAutoSdkSysroot = true;
				if (AutoSdkSysrootMissing())
				{
					Logger.LogInformation("Wasm: the emscripten cache has no sysroot; running the AutoSDK setup again");
					InvalidateCurrentlyInstalledAutoSDK();
				}
			}
			return true;
		}

		/// <summary>The setup hook only writes OutputEnvVars.txt; it needs no elevation</summary>
		protected override bool DoesHookRequireAdmin(SDKHookType Hook) => false;

		/// <summary>
		/// The setup hook runs embuilder, which takes its Python from the EMSDK_PYTHON the hook inherits from this process. Off Windows
		/// only, and never over an EMSDK_PYTHON already set (GetPythonExe is then null).
		/// </summary>
		protected override bool RunAutoSDKHooks(string PlatformSDKRoot, string SdkVersionString, string AutoSDKLevel, SDKHookType Hook, bool bHookCanBeNonExistent = true)
		{
			FileReference? PythonExe = Hook == SDKHookType.Install && HostNeedsEmsdkEnvironment ? GetPythonExe() : null;
			if (PythonExe == null)
			{
				return base.RunAutoSDKHooks(PlatformSDKRoot, SdkVersionString, AutoSDKLevel, Hook, bHookCanBeNonExistent);
			}
			string? PreviousPython = Environment.GetEnvironmentVariable("EMSDK_PYTHON");
			Environment.SetEnvironmentVariable("EMSDK_PYTHON", PythonExe.FullName);
			try
			{
				return base.RunAutoSDKHooks(PlatformSDKRoot, SdkVersionString, AutoSDKLevel, Hook, bHookCanBeNonExistent);
			}
			finally
			{
				Environment.SetEnvironmentVariable("EMSDK_PYTHON", PreviousPython);
			}
		}

		// The variables that name a manual emsdk, in the order UBT reads them, as the user set them: SetEmsdkEnvironment later
		// exports EMSDK for whichever emsdk UBT picked
		static readonly (string Name, string? Value)[] ManualSdkVariables =
			new[] { "WASM_EMSDK_ROOT", "EMSDK" }.Select(Name => (Name, Environment.GetEnvironmentVariable(Name))).ToArray();

		protected override SDKStatus HasRequiredManualSDKInternal()
		{
			// A hooked AutoSDK folder is set up by the AutoSDK flow, which exports WASM_EMSDK_ROOT or EMSDK;
			// until that has run, it does not count as a manual install
			if (bUseAutoSdkHook.Value
				&& String.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("WASM_EMSDK_ROOT"))
				&& String.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("EMSDK")))
			{
				return SDKStatus.Invalid;
			}

			string? Version = GetInstalledSDKVersion();
			bool bLauncherExists = File.Exists(Path.Combine(GetEmscriptenDir().FullName, OperatingSystem.IsWindows() ? "em++.exe" : "em++"))
				|| File.Exists(Path.Combine(GetEmscriptenDir().FullName, "em++.bat"));
			GetValidVersionRange(out string? MinVersion, out string? MaxVersion);
			bool bInRange = TryConvertVersionToInt(Version, out ulong Installed, null)
				&& (MinVersion == null || (TryConvertVersionToInt(MinVersion, out ulong Min, null) && Installed >= Min))
				&& (MaxVersion == null || (TryConvertVersionToInt(MaxVersion, out ulong Max, null) && Installed <= Max));
			if (!(bLauncherExists && bInRange))
			{
				Logger.LogDebug("{Hint} (installed version: {Version})", GetInstallHint(), Version ?? "none");
				// bUseAutoSdkHook: the variables came from the AutoSDK hook, not from the user
				if (!bUseAutoSdkHook.Value)
				{
					ReportInvalidManualSDKVariable(ManualSdkVariables, "emscripten", "upstream/emscripten", Version, GetMainVersionOrNull() ?? "(Wasm_SDK.json MainVersion)",
						"Engine/Platforms/Wasm/Docs/GettingStarted.md, \"Pitfall: a stale EMSDK\"");
				}
				return SDKStatus.Invalid;
			}
			return SDKStatus.Valid;
		}
	}
}
