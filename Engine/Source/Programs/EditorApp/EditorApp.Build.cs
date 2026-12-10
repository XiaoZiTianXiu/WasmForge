// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildTool;

// The code and rules of standalone editor apps. Each app is its own Editor target with its own project, plugin list
// and config, and its own launch module, <App>/Source/<App>, whose rules derive from these. This compiles EditorApp's
// code into that module, so the code stays here while each executable carries its own icon and name from the
// resource file in its module. EditorApp knows none of the apps.
public class EditorApp : ModuleRules
{
	public EditorApp(ReadOnlyTargetRules Target) : base(Target)
	{
		if (Target.Type != TargetType.Editor)
		{
			throw new BuildException("EditorApp is for Editor targets only.");
		}

		if (GetType() == typeof(EditorApp))
		{
			// Built once for every app, EditorApp's own resources could only carry the engine's icon and name.
			if (Target.LaunchModuleName == Name)
			{
				throw new BuildException("EditorApp is not a launch module. Give the app a launch module of its own, <App>/Source/<App>, whose rules derive from EditorApp (see EditorApp/README.md).");
			}
		}
		else
		{
			// An app's launch module: <App>/Source/<App>, with the app's folder beside this one.
			DirectoryReference ProgramsDirectory = new DirectoryReference(ModuleDirectory).ParentDirectory!.ParentDirectory!.ParentDirectory!;
			if (!ConditionalAddModuleDirectory(DirectoryReference.Combine(ProgramsDirectory, "EditorApp")))
			{
				throw new BuildException($"{Name} derives from EditorApp but is not in <App>/Source/<App> beside EditorApp.");
			}
		}

		// LaunchEngineLoop dependencies
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ApplicationCore",
				"AssetRegistry",
				"BuildSettings",
				"Core",
				"CoreUObject",
				"DesktopPlatform",
				"Engine",
				"InputCore",
				"InstallBundleManager",
				"MediaUtils",
				"Messaging",
				"MoviePlayer",
				"MoviePlayerProxy",
				"Projects",
				"PreLoadScreen",
				"RenderCore",
				"RHI",
				"Slate",
				"SlateCore",
				"StandaloneRenderer",
				"TraceLog",
				"ProfileVisualizer"
			}
		);

		// LaunchEngineLoop IncludePath dependencies
		PrivateIncludePathModuleNames.AddRange(
			new string[] {
				"Launch",
				"AutomationWorker",
				"AutomationController",
				"AutomationTest",
				"DerivedDataCache",
				"HeadMountedDisplay",
				"MRMesh",
				"SlateRHIRenderer",
				"SlateNullRenderer",
			}
		);

		// LaunchEngineLoop editor dependencies
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"PropertyEditor",
				"DerivedDataCache",
				"ToolWidgets",
				"UnrealEd"
			});

		if (Target.Configuration != UnrealTargetConfiguration.Shipping)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AutomationController",
					"AutomationTest",
					"AutomationWorker",
				});
		}

		// Main frame provider: the app seeds the editor root window without spawning the LevelEditor tab.
		PrivateDependencyModuleNames.Add("MainFrame");

		// The main menu is generated from a tool menu, which the app builds itself in place of the level editor.
		PrivateDependencyModuleNames.Add("ToolMenus");

		// The app opens projects without being their editor; build the editor-executable handoff out. LaunchEngineLoop
		// reads this only where it has the gate (mainline CL 56754242). Without it an outside project relaunches UnrealEditor.exe.
		PrivateDefinitions.Add("UE_ALLOW_EDITOR_EXECUTABLE_HANDOFF=0");

		// LaunchEngineLoop.cpp compiles into this module, and only reports a DebugGame build as one when this is set,
		// as Launch.Build.cs does. Without it the plugin manager looks for the Development receipt.
		PrivateDefinitions.Add("UE_BUILD_DEVELOPMENT_WITH_DEBUGGAME=" + (Target.Configuration == UnrealTargetConfiguration.DebugGame ? "1" : "0"));

		// Each platform has its own entry point under Private/<Platform>.
		if (Target.Platform.IsInGroup(UnrealPlatformGroup.Windows))
		{
			// The Agility SDK exports are only read from the executable, so the launch module has to carry them.
			PrivateDependencyModuleNames.Add("AgilitySDK");
		}
		else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Linux))
		{
			PrivateDependencyModuleNames.Add("UnixCommonStartup");
		}
	}
}
