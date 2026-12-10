// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using HordeServer.Plugins;

namespace HordeServer
{
	/// <summary>
	/// Configuration for the ExamplePlugin plugin
	/// </summary>
	public class ExamplePluginConfig : IPluginConfig
	{
		/// <summary>
		/// The Greeting provided by the example plugin
		/// </summary>
		public string GreetingMessage { get; set; } = "Default Greeting";

		/// <inheritdoc/>
		public void PostLoad(PluginConfigOptions configOptions)
		{			
		}
	}
}
