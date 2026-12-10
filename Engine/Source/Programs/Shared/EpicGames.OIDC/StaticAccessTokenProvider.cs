// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.OIDC;

/// <summary>
/// Interface to support getting a static access token.
/// </summary>
public interface IStaticAccessTokenProvider
{
	/// <summary>
	/// The static access token, if one exists, or <see langword="null"/>.
	/// </summary>
	string? AccessToken { get; }
}

/// <summary>
/// Static access token provider that never provides a static access token.
/// </summary>
public sealed class NullStaticAccessTokenProvider : IStaticAccessTokenProvider
{
	/// <inheritdoc/>
	public string? AccessToken => null;
}
