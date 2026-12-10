// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildBase;
using UnrealBuildTool;

// Unreal Canvas without a full project: the editor engine with UnrealCanvasBridge's panel as the whole window.
[SupportedPlatforms(UnrealPlatformClass.Desktop)]
public class UnrealCanvasAppTarget : TargetRules
{
	public UnrealCanvasAppTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		bExplicitTargetForType = true;
		bGenerateProgramProject = true;
		SolutionDirectory = "Programs/UnrealCanvas";
		// The app's own launch module, on EditorApp's code, so the executable carries the app's icon and name.
		LaunchModuleName = "UnrealCanvasApp";
		LinkType = TargetLinkType.Modular;

		// The launcher finds the app's project from the executable's name, so the Mac bundle keeps the target's.
		MacPlatform.bForceTargetNameAsExeName = true;

		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;

		bBuildDeveloperTools = true;
		bUsesSlate = true;

		// Nothing launches a console variant.
		bBuildAdditionalConsoleApp = false;

		// Editor targets enable engine plugins by default; the app stays lean and explicit.
		bAllowEnginePluginsEnabledByDefault = false;

		// The plugin manager reads these from the app's receipt at startup. An outside code project's own editor
		// receipt is found first and replaces them, so outside projects are content-only.
		EnablePlugins.AddRange(new string[]
		{
			// The Unreal Canvas panel, its native viewers and its MCP tools. The parent plugin brings UnrealCanvasBridge,
			// UnrealCanvasGraph and UnrealCanvasAnnotations, which are hidden, and is the one the Plugins window lists.
			"UnrealCanvas",

			// Video players the punch asks for by name: a TMV plays only through ImgMedia, WebM and Matroska
			// go to WebMMedia first. Both are default-on plugins, so they are off here unless listed.
			"ImgMedia",
			"WmfMedia",
			"WebMMedia",

			// UnrealCanvasBridge references the splat plugin as optional, so it is named here.
			"GaussianSplat",

			// Without a data source the content browser lists no assets.
			"ContentBrowserAssetDataSource",
			"ContentBrowserClassDataSource",

			// Asset definitions and the reference viewer for the textures and meshes Unreal Canvas imports.
			"EngineAssetDefinitions",
			"AssetManagerEditor",

			// Lets a user turn on a plugin an opened project needs without a target change.
			"PluginBrowser",
		});

		// No WindowsPlatform.ApplicationIcon: UBT compiles it into the resource every shared engine module links, so each
		// switch between building this app and an editor relinks all of them. The icon is in the launch module's resources.

		// A shared Editor target's executable is otherwise named after the shared application, UnrealEditor, and would
		// replace the editor's. Named after the target instead, in Engine/Binaries beside the editor libraries it imports,
		// as LiveLinkHub does.
		const string ExeName = "UnrealCanvasApp";
		OutputFile = "Binaries/" + Platform.ToString() + "/" + ExeName;
		if (Configuration != UndecoratedConfiguration)
		{
			OutputFile += "-" + Platform.ToString() + "-" + Configuration.ToString();
		}
		if (Platform == UnrealTargetPlatform.Win64)
		{
			OutputFile += ".exe";
		}

		// Startup reads the enabled plugins from the receipt in the app's project Binaries folder. A build without
		// -Project= writes it to Engine/Binaries only, so copy it across.
		DirectoryReference ProjectDir = DirectoryReference.Combine(Unreal.EngineDirectory, "Source", "Programs", ExeName);
		FileReference ReceiptSrcPath = TargetReceipt.GetDefaultPath(Unreal.EngineDirectory, ExeName, Platform, Configuration, Architectures);
		FileReference ReceiptDestPath = TargetReceipt.GetDefaultPath(ProjectDir, ExeName, Platform, Configuration, Architectures);
		if (ReceiptSrcPath != ReceiptDestPath)
		{
			DirectoryReference.CreateDirectory(ReceiptDestPath.Directory);
			PostBuildSteps.Add(Platform == UnrealTargetPlatform.Win64
				? $"if exist \"{ReceiptSrcPath}\" copy /Y \"{ReceiptSrcPath}\" \"{ReceiptDestPath}\""
				: $"if [ -f \"{ReceiptSrcPath}\" ]; then cp -a \"{ReceiptSrcPath}\" \"{ReceiptDestPath}\"; fi");
		}
	}
}
