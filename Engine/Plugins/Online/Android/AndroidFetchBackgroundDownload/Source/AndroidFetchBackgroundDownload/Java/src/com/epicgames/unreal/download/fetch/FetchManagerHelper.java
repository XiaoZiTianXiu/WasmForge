// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

package com.epicgames.unreal.download.fetch;

import com.epicgames.unreal.Logger;
import com.epicgames.unreal.GameActivity;

import android.content.Context;
import android.content.SharedPreferences;

import java.io.File;

public class FetchManagerHelper {

	public final static String TEMP_DOWNLOAD_ROOT_PATH_KEY = "TempDownloadRootPath";

	public static void InitSharedManager(Context context)
	{
		if (SharedManager == null) {
			final SharedPreferences preferences = context.getSharedPreferences("BackgroundPreferences", context.MODE_PRIVATE);

			// cleanup all temp content not in a directory named the same as our build version
			String tempDownloadRootPath = null;
			try {
				tempDownloadRootPath = preferences.getString(TEMP_DOWNLOAD_ROOT_PATH_KEY, null);
			} catch (ClassCastException notPresent) {}
			if (tempDownloadRootPath != null && !tempDownloadRootPath.isEmpty()) {
				File[] files = new File(tempDownloadRootPath).listFiles();
				if (files != null) {
					int deletedCount = 0;
					for (File file : files) {
						if (!file.getName().endsWith("DownloadDescriptionJSONs") &&
							!file.getName().endsWith("DownloadDescriptions") &&
							!file.getName().endsWith("URLMap") &&
							!file.getName().equals(GameActivity.BGDL_BUILD_VERSION)) {
							Log.debug("cleaning up: " + file.getName());
							DeleteRecursive(file);
							++deletedCount;
						}
					}
					Log.debug("InitSharedManager: removed " + deletedCount + " files/directories from temp download directory: " + tempDownloadRootPath);
				} else {
					Log.debug("InitSharedManager: temp download directory did not exist: " + tempDownloadRootPath);
				}
			} else {
				Log.debug("InitSharedManager: no known temp download directory to clean up");
			}

			// create shared manager
			SharedManager = FetchManager.GetSharedManager();
		} else {
			Log.debug("InitSharedManager: ignoring subsequent calls");
		}
	}

	public static FetchManager GetSharedManager()
	{
		if (SharedManager == null) {
			Log.debug("GetSharedManager() called too early, InitSharedManager not yet called!");
			SharedManager = FetchManager.GetSharedManager();
		}
		return SharedManager;
	}

	private static Logger Log = new Logger("UE", "FetchManagerHelper");
	private static FetchManager SharedManager = null;

	public static boolean DeleteRecursive(File fileOrDirectory) {
		if (fileOrDirectory.isDirectory()) {
			for (File child : fileOrDirectory.listFiles()) {
				DeleteRecursive(child);
			}
		}
		return fileOrDirectory.delete();
	}
}
