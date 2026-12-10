// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

// Shared implementation of UnrealConsole's startup, run-mode dispatch and MCP integration. A plugin
// (not an engine module) so it may depend on other plugins (ToolsetRegistry, MCP, EditorScripting...).
// Built as a DLL for the editor (runtime-loaded by UnrealEditor.exe -unrealconsole after plugin
// discovery) and statically linked into the monolithic UnrealConsole.exe. Keeping the plugin-
// dependent code here rather than in the Launch module / exe is what avoids load-time plugin imports
// on the executable - see UnrealConsoleBoot.cpp.
public class UnrealConsoleRuntime : ModuleRules
{
	public UnrealConsoleRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UnrealEd",
			"EditorSubsystem",
			"Projects",
			"GameplayTags",
			"UnrealConsoleRuntimeAPI",

			"AssetTools",
			"AssetRegistry",
			"DerivedDataCache",
			"EditorScriptingUtilities",
			"InterchangeImport",
			"AnimationDataController",
			"PropertyAccessEditor",

			"Sockets",
			"Networking",

			"SourceControl",
			"PerforceSourceControl",

			"HTTPServer",
			"Json",
			"JsonUtilities",
			"DeveloperSettings",
			"ModelContextProtocol",
			"ModelContextProtocolEngine",
			// ModelContextProtocolEditor owns the ToolsetRegistry->MCP bridge (meta-tools + adapter);
			// loaded at startup so UnrealConsole no longer hand-rolls its own adapter/tool-search.
			"ModelContextProtocolEditor",
			// ToolsetRegistry provides the public UToolsetRegistry::RegisterToolsetClass API used by
			// UCMcpIntegration; ToolsetRegistryEditor provides UToolsetLibrary (SetObjectProperties, ...)
			// used by UCAssetToolset. ToolsetRegistryEngine (the GEngine-backed WorldContextObject
			// resolver) is intentionally NOT pulled in: UnrealConsole is headless with no GEngine.
			// ToolsetCore provides IToolsetProvider/UToolsetProvider, named directly in
			// UnrealConsoleStartup.cpp's UToolsetProvider::StaticClass() call.
			"ToolsetRegistry",

			"RenderCore",
			"RHI",
			"SlateCore",
		});

		// UE59_COMPAT: UE6 split ToolsetCore and ToolsetRegistryEditor out of ToolsetRegistry; 5.9 has
		// them once the AI stack lands at the UE6 pin. Until then UC builds against 5.8's single
		// ToolsetRegistry module and 5.8's MCP server API (UnrealConsoleCompat.h, UC_WITH_TOOLSETCORE).
		bool bHasToolsetCore = System.IO.Directory.Exists(System.IO.Path.Combine(EngineDirectory, "Source", "Runtime", "ToolsetCore"))
			&& System.IO.Directory.Exists(System.IO.Path.Combine(EngineDirectory, "Plugins", "Experimental", "ToolsetRegistry", "Source", "ToolsetRegistryEditor"));
		if (bHasToolsetCore)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "ToolsetCore", "ToolsetRegistryEditor" });
		}
		PrivateDefinitions.Add("UC_WITH_TOOLSETCORE=" + (bHasToolsetCore ? "1" : "0"));
		string PythonHeader = System.IO.Path.Combine(EngineDirectory, "Plugins", "Experimental", "PythonScriptPlugin", "Source", "PythonScriptPlugin", "Public", "IPythonScriptPlugin.h");
		bool bHasPyResolver = System.IO.File.Exists(PythonHeader) && System.IO.File.ReadAllText(PythonHeader).Contains("OnResolveMissingUnrealName");
		PrivateDefinitions.Add("UC_WITH_PY_RESOLVER=" + (bHasPyResolver ? "1" : "0"));
		bool bHasPyMakeBreakReport = System.IO.File.Exists(PythonHeader) && System.IO.File.ReadAllText(PythonHeader).Contains("ReportUnresolvedMakeBreakFunctions");
		PrivateDefinitions.Add("UC_WITH_PY_MAKEBREAK_REPORT=" + (bHasPyMakeBreakReport ? "1" : "0"));
		// Late shader registration in RenderCore: rendering on demand
		bool bHasLateShaderRegistration = System.IO.File.Exists(System.IO.Path.Combine(EngineDirectory, "Source", "Runtime", "RenderCore", "Private", "LateShaderRegistration.h"));
		PrivateDefinitions.Add("UC_WITH_RENDERING=" + (bHasLateShaderRegistration ? "1" : "0"));

		// UE 5.9: the daemon session token comes from the OS generator (BCryptGenRandom)
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.Add("bcrypt.lib");
		}

		// IPythonScriptPlugin only: the plugin is reached through its module interface at runtime, never linked
		PrivateIncludePathModuleNames.Add("PythonScriptPlugin");
	}
}
