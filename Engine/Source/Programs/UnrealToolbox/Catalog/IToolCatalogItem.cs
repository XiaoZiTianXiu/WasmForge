// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using EpicGames.Horde.Tools;

namespace UnrealToolbox
{
	/// <summary>
	/// Describes a tool available to be installed
	/// </summary>
	public interface IToolCatalogItem
	{
		/// <summary>
		/// Identifier for the tool
		/// </summary>
		ToolId Id { get; }

		/// <summary>
		/// Name of the tool
		/// </summary>
		string Name { get; }

		/// <summary>
		/// Description for the tool
		/// </summary>
		string Description { get; }

		/// <summary>
		/// Latest available version of the tool
		/// </summary>
		ToolDeploymentInfo? Latest { get; }

		/// <summary>
		/// The current tool deployment
		/// </summary>
		CurrentToolDeploymentInfo? Current { get; }

		/// <summary>
		/// Pending tool deployment, if an install or uninstall operation 
		/// </summary>
		PendingToolDeploymentInfo? Pending { get; }

		/// <summary>
		/// Source provenance information for this tool, if known
		/// </summary>
		ToolSourceInfo? Source { get; }

		/// <summary>
		/// Display names of tools this tool depends on
		/// </summary>
		IReadOnlyList<string> DependencyNames { get; }

		/// <summary>
		/// Display names of installed tools that depend on this tool.
		/// When non-empty, this tool cannot be uninstalled.
		/// </summary>
		IReadOnlyList<string> RequiredByNames { get; }

		/// <summary>
		/// Whether this tool is pinned by the user
		/// </summary>
		bool IsPinned { get; }

		/// <summary>
		/// Order in which the tool was pinned (lower values pinned first)
		/// </summary>
		int PinOrder { get; }

		/// <summary>
		/// Callback for the item state changing
		/// </summary>
		event Action? OnItemChanged;

		/// <summary>
		/// Cancel any pending installation
		/// </summary>
		void Cancel();

		/// <summary>
		/// Start installing this tool or updating it to the latest version
		/// </summary>
		void Install();

		/// <summary>
		/// Start uninstalling this tool
		/// </summary>
		void Uninstall();

		/// <summary>
		/// Run this tool
		/// </summary>
		void Run();
	}

	/// <summary>
	/// Indicates the kind of source a tool originates from
	/// </summary>
	public enum ToolSourceKind
	{
		/// <summary>Horde server</summary>
		Horde,

		/// <summary>GitHub marketplace</summary>
		GitHub,

		/// <summary>UnrealGameSync Perforce marketplace</summary>
		UnrealGameSync
	}

	/// <summary>
	/// Describes where a tool originates from
	/// </summary>
	/// <param name="Kind">The source kind (Horde or GitHub)</param>
	/// <param name="Detail">Human-readable detail such as server hostname or marketplace name</param>
	public record class ToolSourceInfo(ToolSourceKind Kind, string Detail);

	/// <summary>
	/// Information about a particular tool deployment
	/// </summary>
	/// <param name="Id">Identifier for the deployment</param>
	/// <param name="Version">Version number for this deployment</param>
	public record class ToolDeploymentInfo(ToolDeploymentId Id, string Version);

	/// <summary>
	/// Information about an installed tool deployment
	/// </summary>
	/// <param name="Id">Identifier for the deployment</param>
	/// <param name="Version">Version number for this deployment</param>
	/// <param name="Dir">Directory containing the tool</param>
	/// <param name="Config">Configuration for the tool</param>
	public record class CurrentToolDeploymentInfo(ToolDeploymentId Id, string Version, DirectoryReference Dir, ToolConfig Config) : ToolDeploymentInfo(Id, Version);

	/// <summary>
	/// Information about a pending tool installation
	/// </summary>
	/// <param name="Failed">Whether the installation failed</param>
	/// <param name="Message">Current status message</param>
	/// <param name="Deployment">Information about the pending deployment</param>
	/// <param name="ShowLogLink">Whether to show a link to the log</param>
	public record class PendingToolDeploymentInfo(bool Failed, string? Message, ToolDeploymentInfo? Deployment, bool ShowLogLink = false);
}
