// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Acls;

namespace HordeServer.Secrets
{
	/// <summary>
	/// ACL actions for secrets
	/// </summary>
	public static class SecretAclAction
	{
		/// <summary>
		/// View a credential
		/// </summary>
		public static AclAction ViewSecret { get; } = new AclAction("ViewSecret");
	}
}
