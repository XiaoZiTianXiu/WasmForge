// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using EpicGames.Core;
using UnrealBuildBase;
using UnrealBuildTool;
using UnrealBuildTool.Rules;

[SupportedPlatforms(UnrealPlatformClass.Desktop)]
public class UnrealConsoleTarget : TargetRules
{
	public static bool bBuildAsEditorTarget = true;

	public UnrealConsoleTarget(TargetInfo Target) : base(Target)
	{
		LinkType = TargetLinkType.Monolithic;
		// The standalone boot registers a module's reflected types only when the module, or one linking against it, loads
		// (SetDelayCompiledInTypesOfUnloadedModules). It gets which modules link against which from the lists compiled into
		// each module (FCompiledInModuleDependencies), and the Python resolver finds the module behind a type in <exe>.uclasses.
		// Off switches: -NoDelayedTypes at runtime; false here (no table, so nothing is delayed); or
		// GlobalDefinitions.Add("UE_WITH_DELAY_REGISTERED_MODULES=0") to compile the feature out.
		bSupportDelayedCompiledInTypes = true;

		if (bBuildAsEditorTarget)
		{
		    Type = TargetType.Editor;
		    bExplicitTargetForType = true;
		    bGenerateProgramProject = true;
		    bLegalToDistributeBinary = true;
			SolutionDirectory = "Programs/UnrealConsole";
		}
		else
		{
			Type = TargetType.Program;
		}

		LaunchModuleName = "UnrealConsole";
		BuildEnvironment = TargetBuildEnvironment.Unique;

		// When built against an external -project=, write the executable next to its receipt under the
		// project's Binaries (e.g. <Project>/Binaries/Win64/UnrealConsole.exe). UBT only auto-redirects the
		// exe to the project dir for Type==Program targets (UEBuildTarget.bIsUniqueBuildProgramWithExternalProject);
		// as an Editor target the exe otherwise defaults to Engine/Binaries even though the receipt goes to
		// the project. An absolute OutputFile overrides that. With no -project, OutputFile stays null and the
		// exe lands in Engine/Binaries as usual.
		if (bBuildAsEditorTarget && Target.ProjectFile != null)
		{
			string ExeName = UEBuildTargetExtensions.MakeExecutableFileName(
				LaunchModuleName, DecoratedSeparator, Target.Platform, Target.Configuration,
				Target.Architectures, UndecoratedConfiguration);
			OutputFile = System.IO.Path.Combine(
				Target.ProjectFile.Directory.FullName, "Binaries", Target.Platform.ToString(), ExeName);
		}

		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;

		bIsBuildingConsoleApplication = true;

		if (bBuildAsEditorTarget)
		{
		    // Editor targets build a -Cmd console companion by default. UnrealConsole is already a console
		    // app (bIsBuildingConsoleApplication), so the companion is redundant and its GUI-subsystem link
		    // fails looking for WinMain (we provide wmain via INT32_MAIN). Mirrors LiveLinkHub.Target.cs.
		    bBuildAdditionalConsoleApp = false;
		}	

		// UE59_COMPAT (5.9 leaves DebugInfo to the command line and BuildConfiguration.xml): UE6 sets DebugInfoMode.Engine here, which overrides
		// -NoDebugInfo and the tree's BuildConfiguration.xml; pass -DebugInfo=Engine to UBT for UE6's behaviour.
		//DebugInfo = DebugInfoMode.Engine; //!
		EnableDebugInfoPlugins.Add("PerforceSourceControl");
		EnableDebugInfoPlugins.Add("PythonScriptPlugin");

		bCompileAgainstCoreUObject = true;
		bCompileAgainstEngine = true; //!
		bCompileAgainstEditor = true;
		bBuildWithEditorOnlyData = true;
		bCompilePython = true;
		bUseLoggingInShipping = true;
		bCompileWithPluginSupport = true;

		// WITH_DEV_AUTOMATION_TESTS=0 (and WITH_PERF_AUTOMATION_TESTS=0): keep automation-test code out of this
		// headless tool. It strips the test bodies (~13 MB) and is why AutomationTestToolset isn't shipped —
		// with no tests compiled in, its IAutomationControllerManager queries would find nothing to run.
		// NOTE: this does NOT hide the ToolsetRegistry test-fixture toolsets (FakeToolset, ManifestBakerTest):
		// their UCLASS *headers* are unguarded, so UHT still registers the classes regardless of this flag.
		// The scoped name filter in the UnrealConsoleRuntime plugin's UnrealConsoleStartup.cpp toolset scan
		// (skips Test/Fake classes in /Script/ToolsetRegistry) is what actually excludes those.
		bForceDisableAutomationTests = true;

		// The implementation now lives in the UnrealConsoleRuntime plugin (statically linked here). Its
		// .uplugin pulls in ModelContextProtocol / ToolsetRegistry / EditorScriptingUtilities / etc.
		EnablePlugins.Add("UnrealConsoleRuntime");
		EnablePlugins.Add("ModelContextProtocol");
		EnablePlugins.Add("ToolsetRegistry");

		// AllToolsets is the opt-in aggregator (EnabledByDefault=false) that enables every Toolsets/* plugin.
		// The standalone tool wants full toolset coverage, so build them all in; they are NOT auto-loaded at
		// startup (the curated boot skips loading phases) — FUnrealConsole loads them on demand, only in -mcp
		// mode. The editor -unrealconsole path gets these only if a dev separately enables AllToolsets in the
		// editor build, so normal editor sessions stay clean.
		EnablePlugins.Add("AllToolsets");

		if (bBuildAsEditorTarget)
		{
			// ModelContextProtocolEditorTests is a test-only module not needed for headless asset work. ModelContextProtocolEditor itself is REQUIRED — it owns
			// the ToolsetRegistry->MCP bridge that UnrealConsoleRuntime depends on and loads at -mcp startup —
			// so it must stay enabled (do NOT add it back here).
		    DisablePluginModules.Add("ModelContextProtocol", new HashSet<string> { "ModelContextProtocolEditorTests" });

			// UE59_COMPAT: these GoogleTest suites link gmock_main.lib, whose main() then wins over UnrealConsole's
			// wmain in the monolithic link: UnrealConsole.exe -help ran 1,372 RigLogic/DNACalib/GeneSplicer tests.
			DisablePluginModules.Add("RigLogic", new HashSet<string> { "RigLogicLibTest" });
			DisablePluginModules.Add("DNACalib", new HashSet<string> { "DNACalibLibTest" });
			DisablePluginModules.Add("GeneSplicer", new HashSet<string> { "GeneSplicerLibTest" });
		}

		bCompileAgainstApplicationCore = true; //!
		bUsesSlate = true; //!

		bBuildDeveloperTools = true; //!

		// Disabled whatever we can and we don't need
		bCompileCEF3 = false;
		bUsesCEF3 = false;
		bCompileICU = false;
		bWithLiveCoding = false;
		bIncludePluginsForTargetPlatforms = false;
		bCompileChaosVisualDebuggerSupport = false;
		bCompileRewindDebuggerSupport = false;

		WindowsPlatform.bPixProfilingEnabled = false;
		WindowsPlatform.PdbPageSize = 16384;
		WindowsPlatform.bUseBundledDbgHelp = false;

		OptedInModulePlatforms = new UnrealTargetPlatform[] { Target.Platform };
		// targets that remove Android TP need to disable this or it will cause UBT errors (note, this would be better managed
		// in AndroidDeviceProfileSelector.Builkd.cs to detect if the AndroidTP is being built, but that may not be possible)
		GlobalDefinitions.Add("WITH_ANDROID_DEVICE_DETECTION=0");

		// Apple module won't work on Windows when using OptedInModulePlatforms
		// NOTE: Is there a way to specify in the plugin that it needs the Mac target platform?
		if (Platform != UnrealTargetPlatform.Mac)
		{
			DisablePlugins.Add("AppleProResDecoderElectra");
			DisablePlugins.Add("AppleProResMedia");
		}


		GlobalDefinitions.Add("AUTOSDKS_ENABLED=0");
		GlobalDefinitions.Add("UE_WITH_TURNKEY_SUPPORT=0");
		GlobalDefinitions.Add("CSV_PROFILER=0");
		GlobalDefinitions.Add("USE_LOCALIZED_PACKAGE_CACHE=0");

		// As an Editor-type target, AndroidDeviceProfileSelector's editor block is taken and pulls
		// in the Android-only AndroidDeviceDetection module, which OptedInModulePlatforms={Win64}
		// rejects. Its Build.cs honors this define to skip that module + dep.

		// P2P is likely disabled in a project when Monolithic, so disable here to match - likely will not be
		// needed anyway in UnrealConsole
		GlobalDefinitions.Add("WITH_EOS_P2P=0");

		// Last, so it can see every plugin disabled above
		if (bBuildAsEditorTarget && Target.ProjectFile != null)
		{
			ApplyProjectSettings(Target);
		}
	}

	// A project tunes how this target builds against it in its Engine config:
	//   [UnrealConsole.Build]
	//   bEnableGameFeaturePlugins=true                 compile in the plugins under <Project>/Plugins/GameFeatures
	//   +EnablePlugins=<Plugin>
	//   +DisablePlugins=<Plugin>                       plugins that don't build headless
	//   +DisablePluginModules=<Plugin>:<Module>        modules to leave out of a plugin that's otherwise needed
	//   +IgnorePluginDependency=<Plugin>:<Referenced>  plugin references not to follow
	private const string ProjectSettingsSection = "UnrealConsole.Build";

	// "<Plugin>:<Referenced>" pairs ShouldIgnorePluginDependency drops
	private readonly HashSet<string> IgnoredPluginDependencies = new(StringComparer.OrdinalIgnoreCase);

	private void ApplyProjectSettings(TargetInfo Target)
	{
		ConfigHierarchy Config = ConfigCache.ReadHierarchy(ConfigHierarchyType.Engine, Target.ProjectFile.Directory, Target.Platform);
		if (Config.GetArray(ProjectSettingsSection, "EnablePlugins", out List<string> PluginsToEnable))
		{
			EnablePlugins.AddRange(PluginsToEnable);
		}
		if (Config.GetArray(ProjectSettingsSection, "DisablePlugins", out List<string> PluginsToDisable))
		{
			DisablePlugins.AddRange(PluginsToDisable);
		}
		if (Config.GetArray(ProjectSettingsSection, "DisablePluginModules", out List<string> ModulesToDisable))
		{
			foreach (string Entry in ModulesToDisable)
			{
				string[] Parts = Entry.Split(':', 2, StringSplitOptions.TrimEntries);
				if (Parts.Length == 2)
				{
					if (!DisablePluginModules.TryGetValue(Parts[0], out HashSet<string> Modules))
					{
						Modules = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
						DisablePluginModules.Add(Parts[0], Modules);
					}
					Modules.Add(Parts[1]);
				}
			}
		}
		if (Config.GetArray(ProjectSettingsSection, "IgnorePluginDependency", out List<string> DependenciesToIgnore))
		{
			IgnoredPluginDependencies.UnionWith(DependenciesToIgnore);
		}
		if (Config.GetBool(ProjectSettingsSection, "bEnableGameFeaturePlugins", out bool bEnableGameFeaturePlugins) && bEnableGameFeaturePlugins)
		{
			EnableProjectGameFeaturePlugins(Target);
		}
	}

	public override bool ShouldIgnorePluginDependency(PluginInfo ParentInfo, PluginReferenceDescriptor Descriptor)
	{
		return IgnoredPluginDependencies.Contains(ParentInfo.Name + ":" + Descriptor.Name) || base.ShouldIgnorePluginDependency(ParentInfo, Descriptor);
	}

	// Game Feature plugins are EnabledByDefault false and listed nowhere, so a project's editor target enables them
	// itself; the editor builds them all, as DLLs it loads when a feature activates. Do the same here, so assets that
	// use their classes load. Plugins an editor build would leave out are skipped, by the descriptor keys projects
	// mark them with (NeverBuild, TestPlugin, RestrictToBranch). So is one that would bring in a plugin this target
	// disables: UBT enables any plugin an enabled plugin references, DisablePlugins notwithstanding.
	// An optional reference that would bring in a plugin its referencer disallows (DisallowedPlugins) isn't followed:
	// with every feature enabled at once such references exist, and UBT would otherwise fail the build on them.
	private void EnableProjectGameFeaturePlugins(TargetInfo Target)
	{
		DirectoryReference GameFeaturePluginsDir = DirectoryReference.Combine(Target.ProjectFile.Directory, "Plugins", "GameFeatures");
		if (!DirectoryReference.Exists(GameFeaturePluginsDir))
		{
			return;
		}

		// Project plugins replace engine plugins of the same name, as they do in the build
		Dictionary<string, PluginInfo> PluginsByName = new(StringComparer.OrdinalIgnoreCase);
		foreach (PluginInfo Plugin in Plugins.ReadAvailablePlugins(Unreal.EngineDirectory, Target.ProjectFile.Directory, null))
		{
			if (Plugin.Type == PluginType.Project || !PluginsByName.ContainsKey(Plugin.Name))
			{
				PluginsByName[Plugin.Name] = Plugin;
			}
		}
		HashSet<string> Disabled = new(DisablePlugins, StringComparer.OrdinalIgnoreCase);

		foreach (FileReference PluginFile in PluginsBase.EnumeratePlugins(GameFeaturePluginsDir))
		{
			string PluginName = PluginFile.GetFileNameWithoutExtension();
			if (!JsonObject.TryRead(PluginFile, out JsonObject Descriptor))
			{
				continue;
			}

			// UBT's parsed descriptor, which reads both forms DisallowedPlugins comes in (objects, or plain names)
			if (PluginsByName.TryGetValue(PluginName, out PluginInfo Info) && Info.Descriptor.DisallowedPlugins != null)
			{
				HashSet<string> Disallowed = new(Info.Descriptor.DisallowedPlugins, StringComparer.OrdinalIgnoreCase);
				foreach (PluginReferenceDescriptor Reference in Info.Descriptor.Plugins ?? new List<PluginReferenceDescriptor>())
				{
					if (Reference.Enabled && Reference.Optional && Reaches(Reference.Name, Disallowed, PluginsByName))
					{
						IgnoredPluginDependencies.Add(PluginName + ":" + Reference.Name);
					}
				}
			}

			if ((Descriptor.TryGetBoolField("NeverBuild", out bool bNeverBuild) && bNeverBuild)
				|| (Descriptor.TryGetBoolField("TestPlugin", out bool bTestPlugin) && bTestPlugin))
			{
				continue;
			}
			if (Descriptor.TryGetStringField("RestrictToBranch", out string RestrictToBranch)
				&& !Target.Version.BranchName.Equals(RestrictToBranch, StringComparison.OrdinalIgnoreCase))
			{
				continue;
			}
			if (Reaches(PluginName, Disabled, PluginsByName))
			{
				continue;
			}
			EnablePlugins.Add(PluginName);
		}
	}

	// Whether following the enabled references from Start reaches one of Targets, skipping references this target ignores
	private bool Reaches(string Start, HashSet<string> Targets, Dictionary<string, PluginInfo> PluginsByName)
	{
		HashSet<string> Visited = new(StringComparer.OrdinalIgnoreCase);
		Stack<string> Pending = new();
		Pending.Push(Start);
		while (Pending.Count > 0)
		{
			string Plugin = Pending.Pop();
			if (Targets.Contains(Plugin))
			{
				return true;
			}
			if (!Visited.Add(Plugin) || !PluginsByName.TryGetValue(Plugin, out PluginInfo Info) || Info.Descriptor.Plugins == null)
			{
				continue;
			}
			foreach (PluginReferenceDescriptor Reference in Info.Descriptor.Plugins)
			{
				if (Reference.Enabled && !IgnoredPluginDependencies.Contains(Plugin + ":" + Reference.Name))
				{
					Pending.Push(Reference.Name);
				}
			}
		}
		return false;
	}
}
