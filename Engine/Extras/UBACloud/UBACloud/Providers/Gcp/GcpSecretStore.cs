// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Google.Api.Gax.Grpc;
using Google.Cloud.SecretManager.V1;
using Google.Protobuf;
using Grpc.Core;

namespace UBACloud.Providers.Gcp
{
	/// <summary>
	/// Secret Manager secrets of the project; the secrets themselves are created by Terraform.
	/// </summary>
	public sealed class GcpSecretStore : ISecretStore
	{
		readonly SecretManagerServiceClient _client;
		readonly string _project;

		/// <summary>
		/// Creates the store over the generated Secret Manager client.
		/// </summary>
		public GcpSecretStore(SecretManagerServiceClient client, GcpOptions options)
		{
			_client = client;
			_project = options.Project;
		}

		/// <inheritdoc/>
		public async Task<string?> GetAsync(string name, CancellationToken ct)
		{
			try
			{
				AccessSecretVersionRequest request = new AccessSecretVersionRequest { Name = $"projects/{_project}/secrets/{name}/versions/latest" };
				AccessSecretVersionResponse response = await _client.AccessSecretVersionAsync(request, CallSettings.FromCancellationToken(ct));
				return response.Payload.Data.ToStringUtf8();
			}
			catch (RpcException ex) when (ex.StatusCode == StatusCode.NotFound)
			{
				return null;
			}
		}

		/// <inheritdoc/>
		public async Task PutAsync(string name, string value, CancellationToken ct)
		{
			AddSecretVersionRequest request = new AddSecretVersionRequest
			{
				Parent = $"projects/{_project}/secrets/{name}",
				Payload = new SecretPayload { Data = ByteString.CopyFromUtf8(value) },
			};
			await _client.AddSecretVersionAsync(request, CallSettings.FromCancellationToken(ct));
		}
	}
}
