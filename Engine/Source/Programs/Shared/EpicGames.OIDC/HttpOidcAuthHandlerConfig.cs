// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.OIDC;

/// <summary>
/// Configuration for a <see cref="HttpOidcAuthHandler"/>.
/// </summary>
public sealed record HttpOidcAuthHandlerConfig(
	string AllowInteractiveLoginHeaderKey,
	bool AllowInteractiveLogin = true,
	string AuthenticationScheme = "Bearer",
	int MaxAttempts = 3
);
