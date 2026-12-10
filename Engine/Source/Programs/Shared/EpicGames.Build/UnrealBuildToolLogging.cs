// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildBase;

namespace UnrealBuildBase;

/// <summary>
/// Coordinates logging for UnrealBuildTool.
/// </summary>
public static class UnrealBuildToolLogging
{
	/// <summary>
	/// The directory that UnrealBuildTool logs to.
	/// </summary>
	public static DirectoryReference LogDirectory => DirectoryReference.Combine(Unreal.EngineProgramSavedDirectory, "UnrealBuildTool");
}
