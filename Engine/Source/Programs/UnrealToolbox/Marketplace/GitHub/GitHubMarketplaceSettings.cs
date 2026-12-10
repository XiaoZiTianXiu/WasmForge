// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealToolbox
{
	/// <summary>
	/// A single GitHub marketplace entry with its own index repo and credentials.
	/// </summary>
	class GitHubMarketplaceEntry
	{
		/// <summary>
		/// Display name for this marketplace (e.g. "Internal Tools").
		/// </summary>
		public string? Name { get; set; }

		/// <summary>
		/// GitHub server URL. Leave null or empty for github.com, or set to a GitHub Enterprise
		/// URL (e.g. "https://github.mycompany.com").
		/// </summary>
		public string? ServerUrl { get; set; }

		/// <summary>
		/// GitHub owner/repo path for the index repository (e.g. "org/tool-index").
		/// </summary>
		public string? IndexRepo { get; set; }
	}

	/// <summary>
	/// Configuration for the GitHub-based tool marketplace.
	/// Stored in GitHubMarketplace.json under the application data directory.
	/// </summary>
	class GitHubMarketplaceSettings
	{
		/// <summary>
		/// List of configured GitHub marketplace entries.
		/// </summary>
		public List<GitHubMarketplaceEntry> Marketplaces { get; set; } = new List<GitHubMarketplaceEntry>();
	}
}
