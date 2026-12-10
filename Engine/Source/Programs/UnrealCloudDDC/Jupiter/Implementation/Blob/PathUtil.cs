// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;
using System.Reflection;

namespace Jupiter.Implementation;

public static class PathUtil
{
	public static string ResolvePath(string path)
	{
		return Environment.ExpandEnvironmentVariables(path)
			.Replace("$(ExecutableLocation)", Path.GetDirectoryName(Assembly.GetEntryAssembly()!.Location), StringComparison.OrdinalIgnoreCase);
	}
}
