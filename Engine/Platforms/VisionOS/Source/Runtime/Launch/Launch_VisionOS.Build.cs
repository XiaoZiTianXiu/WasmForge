// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System;
using System.IO;

public class Launch_VisionOS : Launch
{
	protected override bool bAllowSwiftMain => true;

	public Launch_VisionOS(ReadOnlyTargetRules Target) : base(Target)
	{
	}
}
