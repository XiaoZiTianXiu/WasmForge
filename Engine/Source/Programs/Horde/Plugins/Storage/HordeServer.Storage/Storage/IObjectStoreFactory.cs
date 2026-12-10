// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Storage;

namespace HordeServer.Storage
{
	/// <summary>
	/// Service which resolves storage backend instances
	/// </summary>
	public interface IObjectStoreFactory
	{
		/// <summary>
		/// Creates a new storage backend with the given identifier
		/// </summary>
		/// <param name="backendConfig">Configuration object for the storage backend</param>
		/// <returns>New backend instance. This instance should be disposed when the client has finished with it.</returns>
		IObjectStore CreateObjectStore(BackendConfig backendConfig);
	}
}
