// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class IOSLocalNotification : ModuleRules
{
	public IOSLocalNotification(ReadOnlyTargetRules Target) : base(Target)
	{
		bRequiresPlatformSDK = true;

		BinariesSubFolder = "IOS";

		PublicIncludePaths.AddRange(new string[]
		{
			"Runtime/IOS/IOSLocalNotification/Public",
			"Runtime/Engine/Public",
		});
		
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
		});
	}
}
