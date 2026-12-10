// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.Horde.Jobs
{
	/// <summary>
	/// Priority of a job or step
	/// </summary>
	public enum Priority
	{
		/// <summary>
		/// Not specified
		/// </summary>
		Unspecified = 0,

		/// <summary>
		/// Lowest priority
		/// </summary>
		Lowest = 1,

		/// <summary>
		/// Below normal priority
		/// </summary>
		BelowNormal = 2,

		/// <summary>
		/// Normal priority
		/// </summary>
		Normal = 3,

		/// <summary>
		/// Above normal priority
		/// </summary>
		AboveNormal = 4,

		/// <summary>
		/// High priority
		/// </summary>
		High = 5,

		/// <summary>
		/// Highest priority
		/// </summary>
		Highest = 6
	}
}
