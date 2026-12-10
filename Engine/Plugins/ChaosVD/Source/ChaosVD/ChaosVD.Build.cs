// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ChaosVD : ModuleRules
{
	public ChaosVD(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"CoreUObject",
				"Engine",
				"RenderCore",
				"ChaosVDRuntime",
				"TraceServices",
				"ChaosVDData",
				"DesktopPlatform",
				"Projects",
				"InputCore",
				"EditorFramework",
				"UnrealEd",
				"ToolMenus",
				"Slate",
				"SlateCore", 
				"OutputLog",
				"WorkspaceMenuStructure",
				"TraceAnalysis", 
				"TraceBasedDebuggers",
				"TraceBasedDebuggersAnalysis",
				"TraceInsights",
				"TraceLog", 
				"GeometryFramework",
				"GeometryCore",
				"MeshConversion",
				"MeshDescription",
				"StaticMeshDescription", 
				"DynamicMesh",
				"SceneOutliner",
				"TypedElementRuntime",
				"TypedElementFramework",
				"StatusBar",
				"SubobjectEditor",
				"SubobjectDataInterface",
				"PropertyEditor",
				"CommonMenuExtensions", 
				"EditorWidgets", 
				"TedsActorCompatibility",
				"TedsOutliner",
				"ChaosSolverEngine",
				"Sockets",
			}
			);

		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;

		SetupModulePhysicsSupport(Target);
	}
}
