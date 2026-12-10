// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class LiveLinkVRPN : ModuleRules
{
	public LiveLinkVRPN(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Networking",
				"Sockets",
				"LiveLinkInterface",
				"Messaging",
			}
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
			}
			);

		// 3rd party dependencies
		AddThirdPartyDependencies(Target);
	}

	public void AddThirdPartyDependencies(ReadOnlyTargetRules Target)
	{
		string ThirdPartyPath = Path.GetFullPath(Path.Combine(ModuleDirectory, "../../ThirdParty/"));

		// VRPN
		string PathLib = Path.Combine(ThirdPartyPath, "VRPN/Lib");
		string PathInc = Path.Combine(ThirdPartyPath, "VRPN/Include");
		string ArchDir = Target.Platform.IsInGroup(UnrealPlatformGroup.Windows) ? Target.Architecture.WindowsLibDir : "";
		PublicAdditionalLibraries.Add(Path.Combine(PathLib, Target.Platform.ToString(), ArchDir, "Release", "vrpn.lib"));
		PublicAdditionalLibraries.Add(Path.Combine(PathLib, Target.Platform.ToString(), ArchDir, "Release", "quat.lib"));
		PublicIncludePaths.Add(PathInc);
	}
}
