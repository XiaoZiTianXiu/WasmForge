// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class WindowsD3D : ModuleRules
{
	public WindowsD3D(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core"
			}
		);

		AddEngineThirdPartyPrivateStaticDependencies(Target, "DX11", "DX12", "IntelExtensionsFramework");
	}
}
