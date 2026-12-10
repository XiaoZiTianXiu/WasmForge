// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace EpicGames.Perforce
{
	/// <summary>
	/// Options for the p4 unshelve command
	/// </summary>
	[Flags]
	public enum UnshelveOptions
	{
		/// <summary>
		/// No options specified
		/// </summary>
		None = 0,

		/// <summary>
		/// Force the overwriting of writable (but unopened) files during the unshelve operation.
		/// </summary>
		ForceOverwrite = 1,

		/// <summary>
		/// Preview the results of the unshelve operation without actually restoring the files to your workspace.
		/// </summary>
		PreviewOnly = 2,
	}
}
