// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma warning disable CS1591

namespace UnrealToolbox.Plugins.HordeProxy
{
	[Serializable]
	public class HordeProxySettings
	{
		public bool Enabled { get; set; }
		public int Port { get; set; } = 13344;
	}
}
