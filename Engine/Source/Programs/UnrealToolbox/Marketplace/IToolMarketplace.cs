// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#nullable enable

namespace UnrealToolbox
{
	/// <summary>
	/// Interface for a source of tools that can be discovered and installed via the tool catalog.
	/// </summary>
	interface IToolMarketplace
	{
		/// <summary>
		/// Event fired when the marketplace state changes (e.g. connection settings updated).
		/// The tool catalog will re-poll when this fires.
		/// </summary>
		event Action? OnStateChanged;

		/// <summary>
		/// Whether this marketplace has enough local configuration to attempt tool discovery.
		/// </summary>
		bool IsConfigured { get; }

		/// <summary>
		/// Gets the list of tools available from this marketplace.
		/// The marketplace is responsible for its own platform filtering.
		/// </summary>
		/// <param name="cancellationToken">Cancellation token for the operation</param>
		/// <returns>List of tools available from this source</returns>
		Task<IReadOnlyList<MarketplaceTool>> GetToolsAsync(CancellationToken cancellationToken);
	}
}
