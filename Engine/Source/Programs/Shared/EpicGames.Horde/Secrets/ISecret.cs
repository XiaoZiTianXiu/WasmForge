// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;

namespace EpicGames.Horde.Secrets
{
	/// <summary>
	/// Information about a secret
	/// </summary>
	public interface ISecret
	{
		/// <summary>
		/// Identifier for the secret
		/// </summary>
		SecretId Id { get; }

		/// <summary>
		/// The secret values
		/// </summary>
		IReadOnlyDictionary<string, string> Data { get; }
	}

	/// <summary>
	/// Information about a single property of a secret
	/// </summary>
	public interface ISecretProperty
	{
		/// <summary>
		/// Identifier for the secret
		/// </summary>
		SecretId Id { get; }

		/// <summary>
		/// The name of the property from the secret
		/// </summary>
		string Name { get; }

		/// <summary>
		/// The value of the property from the secret
		/// </summary>
		string Value { get; }
	}
}
