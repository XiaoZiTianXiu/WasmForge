// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
package com.epicgames.unreal.download;

import androidx.annotation.NonNull;

import com.epicgames.unreal.download.UEDownloadWorker.EDownloadCompleteReason;
import com.epicgames.unreal.download.datastructs.DownloadDescription;

//Interface for a class that wants to be notified when a download completes
public interface DownloadProgressListener
{
	void OnDownloadStart(@NonNull String DestinationLocation, @NonNull String DebugString, long StartTimeUTC);
	void OnDownloadProgress(@NonNull String DestinationLocation, long TotalBytesWritten, long BytesWrittenSinceLastCall);
	void OnDownloadGroupProgress(int GroupID, int Progress, boolean Indeterminate);
	void OnDownloadComplete(@NonNull String DestinationLocation, EDownloadCompleteReason CompleteReason);
	void OnDownloadMetrics(@NonNull String DestinationLocation, long TotalBytesDownloaded, long DownloadDuration, long DownloadStartTimeUTC, long DownloadEndTimeUTC);
	void OnAllDownloadsComplete(boolean bDidAllRequestsSucceed);
	void OnDownloadEnqueued(@NonNull DownloadDescription DownloadDescription);
}