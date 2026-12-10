// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Threading;
using System.Threading.Tasks;

namespace EpicGames.OIDC;

/// <summary>
/// Interface defining configuration for an <see cref="OidcAuthState"/>.
/// </summary>
public interface IOidcAuthStateConfig
{
	/// <summary>
	/// The OIDC provider associated with this auth state.
	/// </summary>
	Task<string> GetOidcProviderAsync(CancellationToken cancellationToken);
}

/// <summary>
/// Configuration for an <see cref="OidcAuthState"/>.
/// </summary>
public sealed class OidcAuthStateConfig(string oidcProvider) : IOidcAuthStateConfig
{
	/// <inheritdoc/>
	public Task<string> GetOidcProviderAsync(CancellationToken cancellationToken) => Task.FromResult(oidcProvider);
}
