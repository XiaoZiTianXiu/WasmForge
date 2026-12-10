// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

class UTmvMediaTranscodeJob;

namespace UE::TmvMediaEditor::TranscodeTask
{
	/**
	 * Adds a task that will create/update a MediaSource asset for the output sequence when the job is finished.
	 * @param InTranscodeJob Transcode job to add the task to.
	 */
	void AddMakeOrUpdateMediaSourceTask(UTmvMediaTranscodeJob* InTranscodeJob);

	/** Returns the long package name of the media source asset made for the output of the given job. */
	FString MakeMediaSourceFullAssetName(const UTmvMediaTranscodeJob* InTranscodeJob);
}
