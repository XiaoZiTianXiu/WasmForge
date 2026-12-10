// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using Gauntlet;

namespace UE
{
	public class ColdCookByTheBook : CookByTheBook
	{
		private readonly string DataCacheFolderPath;

		public ColdCookByTheBook(UnrealTestContext InContext) : base(InContext)
		{
			DataCacheFolderPath = Path.Combine(Context.Options.TempDir, "LocalDataCache");
			RecreateDataCacheFolder();

			BaseEditorCommandLine += @$" -SharedDataCachePath=None -LocalDataCachePath=""{DataCacheFolderPath}"" -ddc=cold";
		}

		public override UnrealTestConfiguration GetConfiguration()
		{
			UnrealTestConfiguration Config = base.GetConfiguration();
			Config.MaxDuration = 60 * 60;

			return Config;
		}

		public override void StopTest(StopReason InReason)
		{
			DeleteDataCacheFolder();
			base.StopTest(InReason);
		}

		private void RecreateDataCacheFolder()
		{
			if (Directory.Exists(DataCacheFolderPath))
			{
				DeleteDataCacheFolder();
			}

			Directory.CreateDirectory(DataCacheFolderPath);
		}

		private void DeleteDataCacheFolder()
		{
			if (!Directory.Exists(DataCacheFolderPath))
			{
				return;
			}

			Directory.Delete(DataCacheFolderPath, true);
		}
	}
}
