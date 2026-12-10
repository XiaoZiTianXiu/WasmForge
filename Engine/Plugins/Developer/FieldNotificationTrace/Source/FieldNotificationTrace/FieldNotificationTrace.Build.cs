// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using System.Collections.Generic;
using UnrealBuildTool;

public class FieldNotificationTrace : ModuleRules 
{
	public FieldNotificationTrace(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"FieldNotification",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"TraceLog",
			});
			
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"GameplayInsights",
				});
		}
	}
}
