// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Acls;

namespace HordeServer.Telemetry
{
	/// <summary>
	/// ACL actions for telemetry operations
	/// </summary>
	public static class TelemetryAclAction
	{
		/// <summary>
		/// Ability to search for various metrics
		/// </summary>
		public static AclAction QueryMetrics { get; } = new AclAction("QueryMetrics");
	}
}
