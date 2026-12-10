// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace Jupiter.Controllers
{
	public static class ProblemTypes
	{
		public static string UseSnapshot { get; set; } = "http://jupiter.epicgames.com/replication/useSnapshot";
		public static string NoDataFound { get; set; } = "http://jupiter.epicgames.com/replication/noReplicationData";
		public static string HashMismatchError { get; set; } = "http://jupiter.epicgames.com/blob/hashMismatch";
	}
}
