// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;

namespace UnrealBuildTool
{
	internal class AvailableConfiguration
	{
		public HashSet<string> Configurations { get; set; } = [];

		public HashSet<string> Platforms { get; set; } = [];

		public string TargetPath { get; set; } = String.Empty;

		public string ProjectPath { get; set; } = String.Empty;

		public string TargetType { get; set; } = String.Empty;
	}
}
