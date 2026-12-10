// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class OnlineServicesXbl : ModuleRules
{
	public OnlineServicesXbl(ReadOnlyTargetRules Target) : base(Target)
	{
		if (GRDK.IsValid(Target))
		{
			ExtraRootPath = ("GSDK", GRDK.GetGDKRoot());
		}

		PublicDependencyModuleNames.AddRange(
			[
				"Core",
				"CoreOnline",
				"Sockets",
				"OnlineServicesInterface",
				"OnlineServicesCommon",
				"GRDK",
				"GDKRuntime",
			]
		);

		PrivateDependencyModuleNames.AddRange(
			[ 
				"ApplicationCore",
				"Engine",
				"OnlineBase",
				"OnlineServicesCommonEngineUtils",
				"XSAPI",
				"Json",
			]
		);
		RuntimeDependencies.Add("$(ProjectDir)/Config/Xbl/*", StagedFileType.NonUFS);
		RuntimeDependencies.Add("$(ProjectDir)/Platforms/GDK/Config/OSS/*", StagedFileType.NonUFS); // legacy path
	}
}
