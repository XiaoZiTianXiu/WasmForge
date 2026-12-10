// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel;
using EpicGames.Core;
using EpicGames.Horde;
using Microsoft.Extensions.Logging;

namespace Horde.Commands
{
	[Command("config", "Updates the configuration for the Horde tool")]
	class ConfigCommand : Command
	{
		[CommandLine("-Server=")]
		[Description("Updates the server URL")]
		public string? Server { get; set; }

		/// <inheritdoc/>
		public override Task<int> ExecuteAsync(ILogger logger)
		{
			if (Server != null)
			{
				HordeOptions.SetDefaultServerUrl(new Uri(Server));
			}

			logger.LogInformation("Server: {Server}", HordeOptions.GetDefaultServerUrl());
			return Task.FromResult<int>(0);
		}
	}
}
