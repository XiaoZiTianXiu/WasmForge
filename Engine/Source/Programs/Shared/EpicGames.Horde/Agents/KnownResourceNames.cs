// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.Horde.Agents
{
	/// <summary>
	/// Standard resource names
	/// </summary>
	public static class KnownResourceNames
	{
		/// <summary>
		/// Number of logical cores including SMT cores (hyper-threading)
		/// </summary>
		public const string LogicalCores = "LogicalCores";

		/// <summary>
		/// Number of physical cores
		/// </summary>
		public const string PhysicalCores = "PhysicalCores";

		/// <summary>
		/// Amount of RAM, in GB
		/// </summary>
		public const string Ram = "RAM";
	}
}
