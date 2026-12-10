// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Threading.Tasks;
using UnrealGameSyncCmd.Utils;

namespace UnrealGameSyncCmd.Commands
{
	internal class UninstallCommand : Command
	{
		public override async Task ExecuteAsync(CommandContext context)
		{
			await InstallUtils.UpdateInstallAsync(false, context.Logger!);
		}
	}
}
