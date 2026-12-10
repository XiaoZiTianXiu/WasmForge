// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
	public class MassEntityEditor : ModuleRules
	{
		public MassEntityEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

			CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Warning;

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"Engine",
					"MassEntity",
					"SlateCore",
					"UnrealEd",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AIGraph",
					"AssetTools",
					"ComponentVisualizers",
					"DetailCustomizations",
					"EditorSubsystem",
					"GraphEditor",
					"InputCore",
					"KismetWidgets",
					"MassCore",
					"MassDeveloper",
					"Projects",
					"PropertyEditor",
					"RenderCore",
					"RewindDebuggerInterface",
					"Slate",
					"ToolMenus",
					"TraceLog",
					"TraceServices",
				}
			);

			if (Target.bBuildDeveloperTools == true)
			{
				PrivateDependencyModuleNames.Add("MessageLog");
				DynamicallyLoadedModuleNames.Add("MassEntityDebugger");
			}
		}
	}
}
