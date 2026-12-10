// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Google.Cloud.Compute.V1;
using Google.Cloud.SecretManager.V1;
using Microsoft.Extensions.Options;
using UBACloud.Commands;

namespace UBACloud.Providers.Gcp
{
	/// <summary>
	/// Registers the GCP provider and secret store for <c>UBACloud:Cloud=gcp</c>.
	/// </summary>
	public static class GcpRegistration
	{
		/// <summary>
		/// Registers <see cref="IHelperProvider"/> and <see cref="ISecretStore"/> backed by GCP. Clients use application default credentials.
		/// </summary>
		public static void AddGcpProvider(IServiceCollection services, IConfiguration configuration)
		{
			services.AddOptions<GcpOptions>()
				.Bind(configuration.GetSection(GcpOptions.Section))
				.ValidateDataAnnotations()
				.ValidateOnStart();
			services.AddSingleton(sp => sp.GetRequiredService<IOptions<GcpOptions>>().Value);

			// Factories, so no credentials are needed until a client is first resolved.
			services.AddSingleton(_ => InstanceGroupManagersClient.Create());
			services.AddSingleton(_ => InstancesClient.Create());
			services.AddSingleton(_ => SecretManagerServiceClient.Create());

			services.AddSingleton<IHelperProvider>(sp => new GcpProvider(
				sp.GetRequiredService<InstanceGroupManagersClient>(),
				sp.GetRequiredService<InstancesClient>(),
				sp.GetRequiredService<GcpOptions>(),
				sp.GetRequiredService<IOptions<BrokerOptions>>().Value.Install,
				sp.GetRequiredService<TimeProvider>()));
			services.AddSingleton<ISecretStore>(sp => new GcpSecretStore(
				sp.GetRequiredService<SecretManagerServiceClient>(),
				sp.GetRequiredService<GcpOptions>()));
		}
	}
}
