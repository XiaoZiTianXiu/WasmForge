// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.Perforce
{
	/// <summary>
	/// Subdirectory under a requested depot path
	/// </summary>
	public class DirsRecord
	{
		/// <summary>
		/// The directory name
		/// </summary>
		[PerforceTag("dir")]
		public string Dir { get; set; }

		/// <summary>
		/// Private constructor for serialization
		/// </summary>
		private DirsRecord()
		{
			Dir = null!;
		}

		/// <summary>
		/// Format this record for display in the debugger
		/// </summary>
		/// <returns>Summary of this revision</returns>
		public override string ToString()
		{
			return Dir;
		}
	}
}
