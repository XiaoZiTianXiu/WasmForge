// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Acls;

namespace HordeServer.Server
{
	/// <summary>
	/// ACL actions for admin operations
	/// </summary>
	public static class AdminAclAction
	{
		/// <summary>
		/// Ability to read any data from the server. Always inherited.
		/// </summary>
		public static AclAction AdminRead { get; } = new AclAction("AdminRead");

		/// <summary>
		/// Ability to write any data to the server.
		/// </summary>
		public static AclAction AdminWrite { get; } = new AclAction("AdminWrite");
	}
}
