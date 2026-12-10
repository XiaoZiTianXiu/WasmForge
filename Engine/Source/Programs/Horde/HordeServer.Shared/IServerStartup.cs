// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.Extensions.DependencyInjection;

namespace HordeServer
{
	/// <summary>
	/// Interface for the main server startup class. Can be used by commands that want to instantiate server services.
	/// </summary>
	public interface IServerStartup
	{
		/// <summary>
		/// Configure services for the server
		/// </summary>
		void ConfigureServices(IServiceCollection services);
	}
}
