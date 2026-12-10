// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Compute;
using HordeCommon.Rpc.Tasks;

namespace HordeServer.Compute
{
	/// <summary>
	/// Request for a compute resource
	/// </summary>
	public class ComputeRequest
	{
		/// <summary>
		/// Requirements for the agent to satisfy this request
		/// </summary>
		public Requirements Requirements { get; }

		/// <summary>
		/// Connection settings for the channel
		/// </summary>
		public ComputeTask Task { get; }

		/// <summary>
		/// Constructor
		/// </summary>
		public ComputeRequest(Requirements requirements, ComputeTask task)
		{
			Requirements = requirements;
			Task = task;
		}
	}
}
