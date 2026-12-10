// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Server
{
	/// <summary>
	/// Interface for the server lifetime service
	/// </summary>
	public interface ILifetimeService
	{
		/// <summary>
		/// Returns true if the server is stopping
		/// </summary>
		bool IsStopping { get; }

		/// <summary>
		/// Gets an awaitable task for the server stopping
		/// </summary>
		Task StoppingTask { get; }
	}
}
