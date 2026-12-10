// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

namespace UnrealBuildTool.Rules
{
	public class OnlineBase : ModuleRules
	{
		public OnlineBase(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Sockets"
				}
			);

			// NOTE:  OnlineBase cannot depend on Engine!
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject"
				}
			);
		}
	}
}