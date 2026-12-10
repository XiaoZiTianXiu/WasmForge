// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class OnlineSubsystemTencent : ModuleRules
{
	public OnlineSubsystemTencent(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDefinitions.Add("ONLINESUBSYSTEM_TENCENT_PACKAGE=1");

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Sockets",
				"HTTP",
				"Json",
				"OnlineSubsystem",
				"PacketHandler",
				"PlayTimeLimit"
			}
		);

		if (Target.bCompileAgainstEngine)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Engine",
					"OnlineSubsystemUtils"
				}
			);
		}

		if (System.IO.Directory.Exists(System.IO.Path.Combine(Target.UEThirdPartySourceDirectory, "Tencent", "WeGame")))
		{
			AddEngineThirdPartyPrivateDynamicDependencies(Target, "WeGame");
			PublicIncludePathModuleNames.Add("WeGame");
			PublicDefinitions.Add("WITH_TENCENTSDK=1");
		}
		else
		{
			PublicDefinitions.Add("WITH_TENCENTSDK=0");
		}

		if (System.IO.Directory.Exists(System.IO.Path.Combine(EngineDirectory, "Restricted/NotForLicensees/Source/ThirdParty/Tencent")))
		{
			AddEngineThirdPartyPrivateDynamicDependencies(Target, "Tencent");
			PublicIncludePathModuleNames.Add("Tencent");
		}

		// Don't want to introduce Tencent dependency when building the base editor
		PrecompileForTargets = PrecompileTargetsType.None;
	}
}
