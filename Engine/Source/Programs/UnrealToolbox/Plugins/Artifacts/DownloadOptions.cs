// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using EpicGames.Horde.Storage;

namespace UnrealToolbox.Plugins.Artifacts
{
	class DownloadOptions
	{
		public Uri BaseUrl { get; set; }
		public RefName RefName { get; set; }
		public DirectoryReference OutputDir { get; set; }
		public bool PatchExistingData { get; set; }

		public DownloadOptions(Uri baseUrl, RefName refName, DirectoryReference outputDir, bool patchExistingData)
		{
			BaseUrl = baseUrl;
			RefName = refName;
			OutputDir = outputDir;
			PatchExistingData = patchExistingData;
		}
	}
}
