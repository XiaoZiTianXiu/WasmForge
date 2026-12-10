// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.Perforce
{
	/// <summary>
	/// Type of a Perforce stream
	/// </summary>
	public enum StreamType
	{
		/// <summary>
		/// A mainline stream
		/// </summary>
		[PerforceEnum("mainline")]
		Mainline,

		/// <summary>
		/// A development stream
		/// </summary>
		[PerforceEnum("development")]
		Development,

		/// <summary>
		/// A release stream
		/// </summary>
		[PerforceEnum("release")]
		Release,

		/// <summary>
		/// A virtual stream
		/// </summary>
		[PerforceEnum("virtual")]
		Virtual,

		/// <summary>
		/// A task stream
		/// </summary>
		[PerforceEnum("task")]
		Task,
	}
}
