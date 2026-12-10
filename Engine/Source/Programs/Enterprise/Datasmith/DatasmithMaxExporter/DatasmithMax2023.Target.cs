// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.Collections.Generic;

public class DatasmithMax2023Target : DatasmithMaxBaseTarget
{
	public DatasmithMax2023Target(TargetInfo Target) : base(Target)
	{
		LaunchModuleName = "DatasmithMax2023";
		ExeBinariesSubFolder = @"3DSMax\2023";

		AddCopyPostBuildStep(Target);
	}
}
