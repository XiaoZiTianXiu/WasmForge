// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Acls;

namespace HordeServer.Build.BuildHealth
{
	/// <summary>
	/// ACL Actions used for build health filters.
	/// </summary>
	public static class BuildHealthFilterAclAction
	{
		/// <summary>
		/// Ability to add, update, and delete build health filters.
		/// </summary>
		public static AclAction AddUpdateDeleteBuildHealthFilter { get; } = new AclAction("AddUpdateDeleteBuildHealthFilter");
	}
}
