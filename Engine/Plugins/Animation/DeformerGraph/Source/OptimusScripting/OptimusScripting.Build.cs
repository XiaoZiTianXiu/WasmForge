// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class OptimusScripting : ModuleRules
	{
		public OptimusScripting(ReadOnlyTargetRules Target) : base(Target)
		{
			IWYUSupport = IWYUSupport.Full;

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"AsyncFunctionResult",
					"Core",
					"CoreUObject",
					"EditorSubsystem",
					"ToolsetCore",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetRegistry",
					"AssetTools",
					"ComputeFramework",
					"Engine",
					"OptimusCore",
					"UnrealEd",
				}
			);
		}
	}
}
