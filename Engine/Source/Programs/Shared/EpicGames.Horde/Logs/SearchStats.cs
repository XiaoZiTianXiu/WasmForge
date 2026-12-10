// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.Horde.Logs
{
	/// <summary>
	/// Stats for a search
	/// </summary>
	public class SearchStats
	{
		/// <summary>
		/// Number of blocks that were scanned
		/// </summary>
		public int NumScannedBlocks { get; set; }

		/// <summary>
		/// Number of bytes that had to be scanned for results
		/// </summary>
		public int NumScannedBytes { get; set; }

		/// <summary>
		/// Number of blocks that were skipped
		/// </summary>
		public int NumSkippedBlocks { get; set; }

		/// <summary>
		/// Number of blocks that had to be decompressed
		/// </summary>
		public int NumDecompressedBlocks { get; set; }

		/// <summary>
		/// Number of blocks that were searched but did not contain the search term
		/// </summary>
		public int NumFalsePositiveBlocks { get; set; }
	}
}
