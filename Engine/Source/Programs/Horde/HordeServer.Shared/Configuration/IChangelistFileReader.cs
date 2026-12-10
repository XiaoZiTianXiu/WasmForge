// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Configuration
{
	/// <summary>
	/// Reads files from a shelved Perforce changelist for config validation and diffing.
	/// </summary>
	public interface IChangelistFileReader
	{
		/// <summary>
		/// Reads all config-like files from a shelved changelist.
		/// </summary>
		/// <param name="changelist">The changelist number (must be shelved)</param>
		/// <param name="cluster">Perforce cluster name (null for default)</param>
		/// <param name="cancellationToken">Cancellation token</param>
		/// <returns>Dictionary mapping config URI to file contents</returns>
		Task<Dictionary<Uri, byte[]>> ReadChangelistFilesAsync(int changelist, string? cluster, CancellationToken cancellationToken);
	}

	/// <summary>
	/// Exception thrown when a changelist cannot be found or described.
	/// </summary>
	public class ChangelistNotFoundException : Exception
	{
		/// <summary>
		/// Constructor
		/// </summary>
		public ChangelistNotFoundException(string message) : base(message)
		{
		}
	}
}
