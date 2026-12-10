// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Secrets.Providers;

/// <summary>
/// Configuration for Azure Key Vault secrets.
/// </summary>
public class AzureKeyVaultConfig
{
	/// <summary>
	/// The Uri to the Azure Key Vault.
	/// </summary>
	public string? VaultUri { get; set; }
}