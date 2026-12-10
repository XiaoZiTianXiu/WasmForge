// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using UnrealBuildTool;

namespace Gauntlet
{
	/// <summary>
	/// Utility for returning the path to a "Latest Good" build
	/// This is used to determine build paths when -build=LKG or -build=LatestGood
	/// </summary>
	public interface IBuildValidator
	{
		string Name { get; }
		bool CanSupportProject(string InProjectName);
		string GetLatestGoodBuild();
	}
}
