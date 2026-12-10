// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;

namespace UnrealGameSyncCmd.Options
{
	internal class ServerOptions
	{
		[CommandLine("-Server=")]
		public string? ServerAndPort { get; set; }

		[CommandLine("-User=")]
		public string? UserName { get; set; }
	}
}
