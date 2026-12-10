// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace EpicGames.Perforce
{
	/// <summary>
	/// Options for the p4 opened command
	/// </summary>
	[Flags]
	public enum OpenedOptions
	{
		/// <summary>
		/// No options specified
		/// </summary>
		None = 0,

		/// <summary>
		/// List open files in all client workspaces
		/// </summary>
		AllWorkspaces = 1,

		/// <summary>
		/// Short output; do not output the revision number or file type. This option is more efficient, particularly when using the -a (all-workspaces) option at large sites.
		/// </summary>
		ShortOutput = 2,

		/// <summary>
		/// List files opened exclusively
		/// </summary>
		Exclusive = 4,
	}
}
