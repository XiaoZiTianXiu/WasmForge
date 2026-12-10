// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Diagnostics;

namespace EpicGames.Perforce
{
	/// <summary>
	/// Record returned by the have command
	/// </summary>
	[DebuggerDisplay("{DepotFile}")]
	public class HaveRecord
	{
		/// <summary>
		/// Depot path to file
		/// </summary>
		[PerforceTag("depotFile")]
		public string DepotFile { get; set; } = String.Empty;

		/// <summary>
		/// Client path to file
		/// </summary>
		[PerforceTag("clientFile")]
		public string ClientFile { get; set; } = String.Empty;

		/// <summary>
		/// Local path to file
		/// </summary>
		[PerforceTag("path")]
		public string Path { get; set; } = String.Empty;

		/// <summary>
		/// Revision of the file on the client
		/// </summary>
		[PerforceTag("haveRev")]
		public int HaveRev { get; set; }

		/// <summary>
		/// Time that the file was synced (local timestamp?)
		/// </summary>
		[PerforceTag("syncTime", Optional = true)]
		public int SyncTime { get; set; }
	}
}
