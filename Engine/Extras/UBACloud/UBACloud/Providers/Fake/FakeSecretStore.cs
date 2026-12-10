// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Concurrent;
using Microsoft.Extensions.Configuration;

namespace UBACloud.Providers.Fake
{
	/// <summary>
	/// In-memory secret store for <c>Cloud=fake</c>, seeded with a known admin secret from <c>UBACloud:Fake:AdminSecret</c>
	/// (default <c>dev-admin</c>) and an empty users document; the broker creates the signing key on start, as on a fresh cloud install.
	/// </summary>
	public sealed class FakeSecretStore : ISecretStore
	{
		readonly ConcurrentDictionary<string, string> _secrets = new ConcurrentDictionary<string, string>(StringComparer.Ordinal);

		/// <summary>
		/// Creates the store for the install named by <c>UBACloud:Install</c>.
		/// </summary>
		public FakeSecretStore(IConfiguration configuration)
		{
			string prefix = $"ubacloud-{configuration["UBACloud:Install"]}-";
			_secrets[prefix + "admin"] = configuration["UBACloud:Fake:AdminSecret"] ?? "dev-admin";
			_secrets[prefix + "users"] = "{}";
		}

		/// <inheritdoc/>
		public Task<string?> GetAsync(string name, CancellationToken ct)
			=> Task.FromResult(_secrets.TryGetValue(name, out string? value) ? value : null);

		/// <inheritdoc/>
		public Task PutAsync(string name, string value, CancellationToken ct)
		{
			_secrets[name] = value;
			return Task.CompletedTask;
		}
	}
}
