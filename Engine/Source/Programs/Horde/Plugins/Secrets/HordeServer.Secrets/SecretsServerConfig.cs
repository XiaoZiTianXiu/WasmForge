// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using HordeServer.Plugins;

namespace HordeServer
{
	/// <summary>
	/// Static configuration for the secrets plugin
	/// </summary>
	public class SecretsServerConfig : PluginServerConfig
	{
		/// <summary>
		/// Whether to enable Amazon Web Services (AWS) specific features
		/// </summary>
		public bool WithAws { get; set; }
	}
}
