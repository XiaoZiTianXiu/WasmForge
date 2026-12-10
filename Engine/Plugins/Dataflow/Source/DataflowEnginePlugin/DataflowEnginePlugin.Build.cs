// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class DataflowEnginePlugin : ModuleRules
	{
		public DataflowEnginePlugin(ReadOnlyTargetRules Target) : base(Target)
		{
			bTreatAsEngineModule = true;
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"GeometryFramework"
				}
			);
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					// NOTE: UVEditorTools is a separate module so that it doesn't rely on the editor.
					// So, do not add editor dependencies here.
	
					"Engine",
					"RenderCore",
					"RHI",
					"DataflowCore",
					"DataflowEngine",
					"Chaos",
					"GeometryCore",
					"DynamicMesh"
				}
			);
		}
	}
}
