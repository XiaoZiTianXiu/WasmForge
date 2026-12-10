// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Tools;

#nullable enable

namespace UnrealToolbox
{
	/// <summary>
	/// Source-agnostic representation of a tool available from a marketplace.
	/// </summary>
	/// <param name="Id">Identifier for the tool</param>
	/// <param name="Name">Display name of the tool</param>
	/// <param name="Description">Description of the tool</param>
	/// <param name="MsiProductId">Optional MSI product ID for Windows installer detection</param>
	/// <param name="LatestDeployment">Latest available deployment, if any</param>
	/// <param name="Source">Provenance information indicating where this tool originates from</param>
	/// <param name="CurrentDeployment">If the tool is already installed externally, its current deployment info</param>
	/// <param name="DependencyIds">Tool IDs that this tool depends on</param>
	record class MarketplaceTool(ToolId Id, string Name, string Description, string? MsiProductId, MarketplaceToolDeployment? LatestDeployment, ToolSourceInfo? Source = null, CurrentToolDeploymentInfo? CurrentDeployment = null, IReadOnlyList<ToolId>? DependencyIds = null);

	/// <summary>
	/// Source-agnostic representation of a tool deployment from a marketplace.
	/// </summary>
	/// <param name="Id">Identifier for this deployment</param>
	/// <param name="Version">Version string for this deployment</param>
	record class MarketplaceToolDeployment(ToolDeploymentId Id, string Version)
	{
		/// <summary>
		/// Delegate that extracts the deployment content into the given directory.
		/// For Horde, this wraps <c>IToolDeployment.Content.ExtractAsync</c>.
		/// For other sources, this could copy files, checkout from git, etc.
		/// </summary>
		public required Func<DirectoryInfo, CancellationToken, Task> ExtractAsync { get; init; }
	}
}
