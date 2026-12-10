// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealToolbox
{
	/// <summary>
	/// JSON model for a per-tool entry in the GitHub index repository.
	/// Each file in the tools/ directory of the index repo deserializes to this type.
	/// </summary>
	class GitHubToolEntry
	{
		/// <summary>
		/// Display name of the tool.
		/// </summary>
		public string Name { get; set; } = String.Empty;

		/// <summary>
		/// Human-readable description of the tool.
		/// </summary>
		public string Description { get; set; } = String.Empty;

		/// <summary>
		/// GitHub owner/repo path for the tool repository (e.g. "org/my-build-tool").
		/// </summary>
		public string Repo { get; set; } = String.Empty;

		/// <summary>
		/// Map of platform RID to asset filename in the GitHub release.
		/// Use this for platform-specific artifacts. Mutually exclusive with <see cref="AssetPattern"/>.
		/// </summary>
		public Dictionary<string, string>? Assets { get; set; }

		/// <summary>
		/// Single asset filename pattern for platform-agnostic artifacts.
		/// Mutually exclusive with <see cref="Assets"/>.
		/// </summary>
		public string? AssetPattern { get; set; }

		/// <summary>
		/// Optional platform filter using RID-style identifiers (e.g. "win-x64", "any").
		/// Null means all platforms.
		/// </summary>
		public List<string>? Platforms { get; set; }

		/// <summary>
		/// Optional Windows MSI product ID for installer detection.
		/// </summary>
		public string? MsiProductId { get; set; }
	}
}
