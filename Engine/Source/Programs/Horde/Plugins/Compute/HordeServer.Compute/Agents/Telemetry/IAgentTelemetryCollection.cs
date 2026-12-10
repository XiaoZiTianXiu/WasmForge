// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Agents;

namespace HordeServer.Agents.Telemetry
{
	/// <summary>
	/// Interface for a collection of agent telemetry documents
	/// </summary>
	public interface IAgentTelemetryCollection
	{
		/// <summary>
		/// Adds a new telemetry event
		/// </summary>
		void Add(AgentId agentId, NewAgentTelemetry telemetry);

		/// <summary>
		/// Finds telemetry samples for an agent in a particular time range
		/// </summary>
		/// <param name="agentId">Agent identifier</param>
		/// <param name="minTimeUtc">Minimum time to return data for</param>
		/// <param name="maxTimeUtc">Maximum time to return data for</param>
		/// <param name="cancellationToken">Cancellation token for the operation</param>
		Task<IReadOnlyList<IAgentTelemetry>> FindAsync(AgentId agentId, DateTime minTimeUtc, DateTime maxTimeUtc, CancellationToken cancellationToken = default);
	}

	/// <summary>
	/// New telemetry data
	/// </summary>
	public record class NewAgentTelemetry(float UserCpuPct, float IdleCpuPct, float SystemCpuPct, int FreeRamMb, int UsedRamMb, int TotalRamMb, long WorkingFreeDiskMb, long WorkingTotalDiskMb, long SystemFreeDiskMb, long SystemTotalDiskMb);
}
