// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.Perforce
{
	/// <summary>
	/// Indicates the status of a changelist
	/// </summary>
	public enum ChangeStatus
	{
		/// <summary>
		/// Include all changes
		/// </summary>
		All,

		/// <summary>
		/// The change is still pending
		/// </summary>
		[PerforceEnum("pending")]
		Pending,

		/// <summary>
		/// The change has been submitted
		/// </summary>
		[PerforceEnum("submitted")]
		Submitted,

		/// <summary>
		/// The change is shelved
		/// </summary>
		[PerforceEnum("shelved")]
		Shelved,
	}
}
