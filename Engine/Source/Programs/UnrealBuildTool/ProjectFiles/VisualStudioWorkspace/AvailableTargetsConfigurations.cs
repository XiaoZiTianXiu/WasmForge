// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;

namespace UnrealBuildTool
{
	internal class AvailableTargetsConfigurations
	{
		public Dictionary<string, AvailableConfiguration> Targets { get; set; } = new();
	}
}
