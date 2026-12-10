// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class InterchangeDispatcher : ModuleRules
	{
		public InterchangeDispatcher(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"Sockets",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Json",
				}
			);

		}
	}
}
