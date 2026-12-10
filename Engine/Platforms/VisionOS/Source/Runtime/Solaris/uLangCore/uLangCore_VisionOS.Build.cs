// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class uLangCore_VisionOS : uLangCore
{
	public uLangCore_VisionOS(ReadOnlyTargetRules Target) : base(Target)
	{
        PublicDefinitions.Add("ULANG_PLATFORM_EXTENSION=1");
	}
}
