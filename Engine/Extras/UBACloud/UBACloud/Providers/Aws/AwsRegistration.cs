// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Amazon;
using Amazon.AutoScaling;
using Amazon.EC2;
using Amazon.SecretsManager;
using Microsoft.Extensions.Options;
using UBACloud.Commands;

namespace UBACloud.Providers.Aws
{
	/// <summary>
	/// Registers the AWS provider and secret store for <c>UBACloud:Cloud=aws</c>.
	/// </summary>
	public static class AwsRegistration
	{
		/// <summary>
		/// Registers <see cref="IHelperProvider"/> and <see cref="ISecretStore"/> backed by AWS. Clients use the SDK's default credential chain (the Lambda execution role).
		/// </summary>
		public static void AddAwsProvider(IServiceCollection services, IConfiguration configuration)
		{
			services.AddOptions<AwsOptions>()
				.Bind(configuration.GetSection(AwsOptions.Section))
				.ValidateDataAnnotations()
				.ValidateOnStart();
			services.AddSingleton(sp => sp.GetRequiredService<IOptions<AwsOptions>>().Value);

			// Factories, so no credentials are needed until a client is first resolved.
			services.AddSingleton<IAmazonAutoScaling>(sp => Region(sp) is RegionEndpoint region ? new AmazonAutoScalingClient(region) : new AmazonAutoScalingClient());
			services.AddSingleton<IAmazonEC2>(sp => Region(sp) is RegionEndpoint region ? new AmazonEC2Client(region) : new AmazonEC2Client());
			services.AddSingleton<IAmazonSecretsManager>(sp => Region(sp) is RegionEndpoint region ? new AmazonSecretsManagerClient(region) : new AmazonSecretsManagerClient());

			services.AddSingleton<IHelperProvider>(sp => new AwsProvider(
				sp.GetRequiredService<IAmazonAutoScaling>(),
				sp.GetRequiredService<IAmazonEC2>(),
				sp.GetRequiredService<AwsOptions>(),
				sp.GetRequiredService<IOptions<BrokerOptions>>().Value.Install,
				sp.GetRequiredService<TimeProvider>()));
			services.AddSingleton<ISecretStore>(sp => new AwsSecretStore(sp.GetRequiredService<IAmazonSecretsManager>()));
		}

		static RegionEndpoint? Region(IServiceProvider services)
		{
			string region = services.GetRequiredService<AwsOptions>().Region;
			return String.IsNullOrEmpty(region) ? null : RegionEndpoint.GetBySystemName(region);
		}
	}
}
