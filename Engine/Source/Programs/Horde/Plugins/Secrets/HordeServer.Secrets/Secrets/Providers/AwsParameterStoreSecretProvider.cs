// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Amazon.SimpleSystemsManagement;
using Amazon.SimpleSystemsManagement.Model;

namespace HordeServer.Secrets.Providers
{
	/// <summary>
	/// Fetches secrets from the AWS parameter store
	/// </summary>
	public class AwsParameterStoreSecretProvider : ISecretProvider
	{
		/// <inheritdoc/>
		public string Name => "AwsParameterStore";

		readonly IAmazonSimpleSystemsManagement _systemsManagement;

		/// <summary>
		/// Constructor
		/// </summary>
		public AwsParameterStoreSecretProvider(IAmazonSimpleSystemsManagement systemsManagement)
		{
			_systemsManagement = systemsManagement;
		}

		/// <inheritdoc/>
		public async Task<string> GetSecretAsync(string path, SecretProviderConfig? config, CancellationToken cancellationToken)
		{
			GetParameterResponse response = await _systemsManagement.GetParameterAsync(new GetParameterRequest { Name = path, WithDecryption = true }, cancellationToken);
			if (response.Parameter == null)
			{
				throw new InvalidOperationException($"Unable to fetch secret '{path}' from AWS parameter store ({response.HttpStatusCode})");
			}
			return response.Parameter.Value;
		}
	}
}
