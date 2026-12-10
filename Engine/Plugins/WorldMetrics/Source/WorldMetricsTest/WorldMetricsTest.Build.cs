// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class WorldMetricsTest : ModuleRules
{
	public WorldMetricsTest(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		/**
		 * Add public dependencies that you statically link with here
		 *	NOTE: Please use the "PrivateDependencyModuleNames" list to add your module unless
		 *		it containing "types" that are required in this module's public headers.
		 */

		PublicDependencyModuleNames.AddRange
		(
			new string[]
			{
				"CoreUObject",
				"WorldMetricsCore",
			}
		);

		PrivateDependencyModuleNames.AddRange
		(
			new string[]
			{
				"Core",
				"Engine",
			}
		);
	}
}
