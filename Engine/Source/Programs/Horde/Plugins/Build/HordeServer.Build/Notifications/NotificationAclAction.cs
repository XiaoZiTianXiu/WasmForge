// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Acls;

namespace HordeServer.Notifications
{
	/// <summary>
	/// ACL actions which apply to notifications
	/// </summary>
	public static class NotificationAclAction
	{
		/// <summary>
		/// Ability to subscribe to notifications
		/// </summary>
		public static AclAction CreateSubscription { get; } = new AclAction("CreateSubscription");
	}
}
