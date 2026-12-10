// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.Horde.Jobs
{
	/// <summary>
	/// Outcome for a jobstep
	/// </summary>
	public enum JobStepOutcome
	{
		/// <summary>
		/// Outcome is not known
		/// </summary>
		Unspecified = 0,

		/// <summary>
		/// Step failed
		/// </summary>
		Failure = 1,

		/// <summary>
		/// Step completed with warnings
		/// </summary>
		Warnings = 2,

		/// <summary>
		/// Step succeeded
		/// </summary>
		Success = 3
	}
}
