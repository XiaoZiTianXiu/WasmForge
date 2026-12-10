// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using HordeServer.Experimental.Notifications;
using Microsoft.Extensions.DependencyInjection;

namespace HordeServer.Tests
{
	/// <summary>
	/// Handles set up of collections, services, fixtures etc during testing
	/// </summary>
	public class ExperimentalTestSetup : BuildTestSetup
	{
		public ExperimentalTestSetup()
		{
			AddPlugin<ExperimentalPlugin>();
		}

		protected override void ConfigureServices(IServiceCollection services)
		{
			base.ConfigureServices(services);

			services.AddSingleton<JobNotificationCollection>();
			services.AddSingleton<IJobNotificationCollection>(sp => sp.GetRequiredService<JobNotificationCollection>());
		}
	}
}