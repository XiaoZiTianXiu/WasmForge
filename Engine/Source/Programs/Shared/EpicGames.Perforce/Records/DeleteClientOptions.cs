// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace EpicGames.Perforce
{
	/// <summary>
	/// Options for the p4 client -d command
	/// </summary>
	[Flags]
	public enum DeleteClientOptions
	{
		/// <summary>
		/// No options
		/// </summary>
		None = 0,

		/// <summary>
		/// Administrators can use the -f option to delete or modify locked workspaces owned by other users.
		/// </summary>
		Force = 1,

		/// <summary>
		/// Allows the deletion of a client even when that client contains shelved changes. Requires the Force option.
		/// </summary>
		DeleteShelved = 2,
	}
}
