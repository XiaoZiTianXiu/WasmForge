// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Commits;
using HordeServer.Streams;

namespace HordeServer.VersionControl
{
	/// <summary>
	/// Version Control interface
	/// </summary>
	public interface IVersionControlService
	{
		/// <summary>
		/// Name of the service
		/// </summary>
		string Name { get; }

		/// <summary>
		/// Creates a commit source for the given stream
		/// </summary>
		/// <param name="streamConfig">Stream to create a commit source for</param>
		/// <returns>Commit source instance</returns>
		public ICommitCollection GetCommits(StreamConfig streamConfig);
	}
}
