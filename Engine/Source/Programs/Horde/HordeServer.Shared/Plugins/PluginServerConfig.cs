// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Plugins
{
	/// <summary>
	/// Base class for plugin server config objects
	/// </summary>
	public class PluginServerConfig
	{
		/// <summary>
		/// Whether the plugin should be enabled or not
		/// </summary>
		public bool? Enabled { get; set; }
	}
}
