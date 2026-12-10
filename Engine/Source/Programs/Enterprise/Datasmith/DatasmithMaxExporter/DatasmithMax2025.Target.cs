// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.Collections.Generic;

public class DatasmithMax2025Target : DatasmithMaxBaseTarget
{
	public DatasmithMax2025Target(TargetInfo Target) : base(Target)
	{
		LaunchModuleName = "DatasmithMax2025";
		ExeBinariesSubFolder = @"3DSMax\2025";

		AddCopyPostBuildStep(Target);
	}
}
