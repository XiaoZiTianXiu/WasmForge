// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UBACloud.Providers
{
	/// <summary>
	/// Named secrets of the install (<c>ubacloud-&lt;install&gt;-*</c>).
	/// </summary>
	public interface ISecretStore
	{
		/// <summary>
		/// Returns the latest value of a secret, or null when it does not exist.
		/// </summary>
		Task<string?> GetAsync(string name, CancellationToken ct);

		/// <summary>
		/// Writes a new value of a secret.
		/// </summary>
		Task PutAsync(string name, string value, CancellationToken ct);

		/// <summary>
		/// Returns the latest value of a secret; when it has none, writes <paramref name="create"/>'s value first.
		/// The returned value is the stored one, which every caller must use.
		/// </summary>
		/// <remarks>
		/// Read, write, re-read is not atomic. The broker, the only writer, is capped at one instance (Cloud Run max instances 1,
		/// Container Apps max replicas 1, Lambda reserved concurrency 1), but Cloud Run and Container Apps cap per revision and may
		/// briefly run two during a rollout. A race on the very first start can then write two values; the store's latest wins on
		/// re-read, so at most the tokens minted in that window stop validating.
		/// </remarks>
		async Task<string> GetOrCreateAsync(string name, Func<string> create, CancellationToken ct)
		{
			string? value = await GetAsync(name, ct);
			if (value != null)
			{
				return value;
			}
			await PutAsync(name, create(), ct);
			return await GetAsync(name, ct) ?? throw new InvalidOperationException($"Secret {name} has no value after writing it.");
		}
	}
}
