// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Acls;

namespace HordeServer.Devices
{
	/// <summary>
	/// ACL actions which apply to devices
	/// </summary>
	public static class DeviceAclAction
	{
		/// <summary>
		/// Ability to read devices
		/// </summary>
		public static AclAction DeviceRead { get; } = new AclAction("DeviceRead");

		/// <summary>
		/// Ability to write devices
		/// </summary>
		public static AclAction DeviceWrite { get; } = new AclAction("DeviceWrite");
	}
}
