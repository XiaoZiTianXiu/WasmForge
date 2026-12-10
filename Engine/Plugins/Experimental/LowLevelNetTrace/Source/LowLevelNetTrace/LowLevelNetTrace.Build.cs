// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;

namespace UnrealBuildTool.Rules
{
	public class LowLevelNetTrace : ModuleRules
	{
		public LowLevelNetTrace(ReadOnlyTargetRules Target) : base(Target)
        {
			PrivateDependencyModuleNames.Add("Core");
		}
	}
}
