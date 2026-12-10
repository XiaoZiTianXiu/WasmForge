// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using HordeServer.Tests;
using Microsoft.Extensions.DependencyInjection;
namespace HordeServer.Example.Plugin.Tests
{
	/// <summary>
	/// Handles set up of collections, services, fixtures etc during testing
	/// </summary>
	public class ExamplePluginTestSetup : BuildTestSetup
	{
		public ExamplePluginTestSetup()
		{
			AddPlugin<ExamplePlugin>();
		}

		protected override void ConfigureServices(IServiceCollection services)
		{
			base.ConfigureServices(services);

		}
	}
}