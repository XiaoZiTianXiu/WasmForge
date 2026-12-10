// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MassTests : TestModuleRules
{
	static MassTests()
	{
		if (InTestMode)
		{
			TestMetadata = new Metadata();
			TestMetadata.TestName = "MassEntity";
			TestMetadata.TestShortName = "Mass Entity";
		}
	}

	public MassTests(ReadOnlyTargetRules Target) : base(Target, true)
	{
		bAllowUETypesInNamespaces = true;

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"MassCore",
				"MassEntity",
			}
		);

		// Access to Internal headers (MassArchetypeData.h etc.) for low-level testing
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "../../Runtime/MassEntity/Internal"));

	}
}
