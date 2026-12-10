// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"

namespace UE::SceneCaptureToolset::Recording
{
	struct FRetentionOutcome
	{
		/** Full paths, oldest first. */
		TArray<FString> DeletedFiles;
		bool bKeptFileExceedsBudget = false;
		int64 TotalBytesAfter = 0;
	};

	/**
	 * Deletes Viewport_*.mp4 files in Directory, oldest first by modification time with ties broken by
	 * name, until their total is at most BudgetBytes. KeptFile is never deleted and is counted in the
	 * total. Other files, and *.partial, are never counted or touched.
	 */
	FRetentionOutcome PruneRecordings(const FString& Directory, int64 BudgetBytes, const FString& KeptFile);

	/** The process writing a partial recording, identified so that a reused process id does not match it. */
	struct FPartialRecordingOwner
	{
		uint32 ProcessId = 0;
		/** Platform process creation time, or 0 where the platform does not report one. */
		int64 ProcessStartTime = 0;
	};

	/** This process, as WritePartialRecordingOwner records it. */
	FPartialRecordingOwner GetCurrentPartialRecordingOwner();

	/** The sidecar beside RecordingPath's .partial that names the process writing it: <name>.mp4.partial.owner. */
	FString GetPartialRecordingOwnerPath(const FString& RecordingPath);

	/** Writes RecordingPath's owner sidecar. False if it could not be written, which leaves the sweep's age rule. */
	bool WritePartialRecordingOwner(const FString& RecordingPath, const FPartialRecordingOwner& Owner);

	/** Deletes RecordingPath's owner sidecar, if any. */
	void DeletePartialRecordingOwner(const FString& RecordingPath);

	/**
	 * Deletes Viewport_*.mp4.partial files in Directory left behind by an editor that exited without finalizing,
	 * and returns their full paths. A partial with an owner sidecar is deleted, with the sidecar, only once the
	 * process the sidecar names is no longer running. One without a sidecar is kept if modified in the last
	 * 10 minutes, since another editor instance may still be writing it. Files that refuse deletion are kept,
	 * and sidecars whose partial is gone are deleted once their owner has exited. Does nothing if Directory
	 * does not exist.
	 */
	TArray<FString> SweepStalePartialRecordings(const FString& Directory);
}
