// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.Extensions.Logging;
using UnrealGameSyncCmd.Utils;

namespace UnrealGameSyncCmd.Commands
{
	internal class VersionCommand : ICommand
	{
		public static void Execute(ILogger logger)
		{
			string version = VersionUtils.GetVersion();
			logger.LogInformation("UnrealGameSync {Version}", version);

		}
	}
}
