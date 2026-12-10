// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Server
{
	/// <summary>
	/// Allows subsystems to advertise the version of bundled tools via the /server/info endpoint
	/// </summary>
	public interface IAgentVersionProvider
	{
		/// <summary>
		/// Returns the version number of the Horde agent
		/// </summary>
		Task<string?> GetAsync(CancellationToken cancellationToken = default);
	}
}

