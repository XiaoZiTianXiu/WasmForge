// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;

namespace UnrealGameSyncCmd.Options
{
	internal class InitCommandOptions : ConfigCommandOptions
	{
		[CommandLine("-Client=")]
		public string? ClientName { get; set; }

		[CommandLine("-Branch=")]
		public string? BranchPath { get; set; }

		[CommandLine("-Project=")]
		public string? ProjectName { get; set; }

		[CommandLine("-ClientRoot=")]
		public string? ClientRoot { get; set; }

		[CommandLine("-IgnoreExistingClients")]
		public bool IgnoreExistingClients { get; set; }
	}
}
