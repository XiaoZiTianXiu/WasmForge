// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealToolbox.Plugins.Artifacts
{
	/// <summary>
	/// Settings for the artifacts plugin
	/// </summary>
	[Serializable]
	public class DownloadSettings
	{
		/// <summary>
		/// Output directory for the download
		/// </summary>
		public string? OutputDir { get; set; }

		/// <summary>
		/// Whether to append the build name to the output directory
		/// </summary>
		public bool AppendBuildName { get; set; }

		/// <summary>
		/// Whether to patch existing data when writing the new build
		/// </summary>
		public bool PatchExistingData { get; set; }

		/// <summary>
		/// Default constructor
		/// </summary>
		public DownloadSettings()
		{ }

		/// <summary>
		/// Copy constructor
		/// </summary>
		public DownloadSettings(DownloadSettings other)
		{
			OutputDir = other.OutputDir;
			AppendBuildName = other.AppendBuildName;
			PatchExistingData = other.PatchExistingData;
		}
	}
}
