// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Azure.Identity;
using Azure.ResourceManager;
using Azure.Security.KeyVault.Secrets;
using Microsoft.Extensions.Options;
using UBACloud.Commands;

namespace UBACloud.Providers.Azure
{
	/// <summary>
	/// Wires the Azure provider and Key Vault secret store for <c>UBACloud:Cloud=azure</c>.
	/// </summary>
	public static class AzureRegistration
	{
		/// <summary>
		/// Registers <see cref="IHelperProvider"/> and <see cref="ISecretStore"/>. Clients are built on first resolve and
		/// authenticate on first call, so resolving touches neither the network nor credentials.
		/// </summary>
		public static void AddAzureProvider(IServiceCollection services, IConfiguration configuration)
		{
			services.AddOptions<AzureOptions>()
				.Bind(configuration.GetSection(AzureOptions.Section))
				.ValidateDataAnnotations()
				.ValidateOnStart();

			// Managed identity on Container Apps; developer logins locally.
			services.AddSingleton(_ => new DefaultAzureCredential());
			services.AddSingleton<IHelperProvider>(sp => new AzureProvider(
				new ArmClient(sp.GetRequiredService<DefaultAzureCredential>(), Options(sp).SubscriptionId),
				Options(sp),
				sp.GetRequiredService<IOptions<BrokerOptions>>().Value.Install,
				sp.GetService<TimeProvider>() ?? TimeProvider.System,
				sp.GetRequiredService<ILogger<AzureProvider>>()));
			services.AddSingleton<ISecretStore>(sp => new AzureSecretStore(
				new SecretClient(new Uri(Options(sp).KeyVaultUri), sp.GetRequiredService<DefaultAzureCredential>())));
		}

		static AzureOptions Options(IServiceProvider services) => services.GetRequiredService<IOptions<AzureOptions>>().Value;
	}
}
