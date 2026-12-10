// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Acls;

namespace HordeServer.Symbols
{
	/// <summary>
	/// ACL actions which apply to symbols
	/// </summary>
	public static class SymbolStoreAclAction
	{
		/// <summary>
		/// Ability to download symbols
		/// </summary>
		public static AclAction ReadSymbols { get; } = new AclAction("ReadSymbols");
	}
}
