// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Azure;
using Azure.Security.KeyVault.Secrets;

namespace UBACloud.Providers.Azure
{
	/// <summary>
	/// Install secrets in Azure Key Vault.
	/// </summary>
	public sealed class AzureSecretStore : ISecretStore
	{
		readonly SecretClient _client;

		/// <summary>
		/// Creates the store on a client for the install's vault.
		/// </summary>
		public AzureSecretStore(SecretClient client)
		{
			_client = client;
		}

		/// <inheritdoc/>
		public async Task<string?> GetAsync(string name, CancellationToken ct)
		{
			try
			{
				Response<KeyVaultSecret> secret = await _client.GetSecretAsync(name, null, ct);
				return secret.Value.Value;
			}
			catch (RequestFailedException ex) when (ex.Status == 404)
			{
				return null;
			}
		}

		/// <inheritdoc/>
		public Task PutAsync(string name, string value, CancellationToken ct)
			=> _client.SetSecretAsync(name, value, ct);
	}
}
