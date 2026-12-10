// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.Horde.Jobs
{
	/// <summary>
	/// Systemic error codes for a job step failing
	/// </summary>
	public enum JobStepError
	{
		/// <summary>
		/// No systemic error
		/// </summary>
		None,

		/// <summary>
		/// Step did not complete in the required amount of time
		/// </summary>
		TimedOut,

		/// <summary>
		/// Step is in is paused state so was skipped
		/// </summary>
		Paused,

		/// <summary>
		/// Step did not complete because the batch exited
		/// </summary>
		Incomplete
	}
}
