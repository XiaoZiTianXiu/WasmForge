// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Security.Cryptography;
using System.Text;
using Amazon.SecretsManager;
using Amazon.SecretsManager.Model;

namespace UBACloud.Providers.Aws
{
	/// <summary>
	/// Secrets Manager secrets of the account and region; the secrets themselves are created by Terraform.
	/// </summary>
	public sealed class AwsSecretStore : ISecretStore
	{
		const int RereadRetries = 3;
		static readonly TimeSpan s_rereadDelay = TimeSpan.FromSeconds(1);

		readonly IAmazonSecretsManager _client;

		/// <summary>
		/// Creates the store over a Secrets Manager client.
		/// </summary>
		public AwsSecretStore(IAmazonSecretsManager client)
		{
			_client = client;
		}

		/// <inheritdoc/>
		public async Task<string?> GetAsync(string name, CancellationToken ct)
		{
			try
			{
				GetSecretValueResponse response = await _client.GetSecretValueAsync(new GetSecretValueRequest { SecretId = name }, ct);
				return response.SecretString;
			}
			catch (ResourceNotFoundException)
			{
				return null;
			}
		}

		/// <inheritdoc/>
		public Task PutAsync(string name, string value, CancellationToken ct)
			=> _client.PutSecretValueAsync(new PutSecretValueRequest { SecretId = name, SecretString = value }, ct);

		/// <inheritdoc/>
		public async Task<string> GetOrCreateAsync(string name, Func<string> create, CancellationToken ct)
		{
			string? value = await GetAsync(name, ct);
			if (value != null)
			{
				return value;
			}
			// The request token is the version id: a fixed one per secret lets only the first put create the initial version.
			PutSecretValueRequest request = new PutSecretValueRequest { SecretId = name, SecretString = create(), ClientRequestToken = InitialVersionId(name) };
			try
			{
				await _client.PutSecretValueAsync(request, ct);
				return request.SecretString;
			}
			// Reusing the token with another value is rejected as either error, depending on the version's state.
			catch (Exception ex) when (ex is ResourceExistsException || ex is InvalidRequestException)
			{
			}
			for (int attempt = 0; ; attempt++)
			{
				value = await GetAsync(name, ct);
				if (value != null)
				{
					return value;
				}
				if (attempt == RereadRetries)
				{
					throw new InvalidOperationException($"Secret {name} has an initial version but no current value.");
				}
				// The read can briefly lag the version a concurrent first start just created.
				await Task.Delay(s_rereadDelay, ct);
			}
		}

		// Secrets Manager accepts 32 to 64 characters; a UUID is the documented form.
		static string InitialVersionId(string name) => new Guid(SHA256.HashData(Encoding.UTF8.GetBytes(name)).AsSpan(0, 16)).ToString("D");
	}
}
