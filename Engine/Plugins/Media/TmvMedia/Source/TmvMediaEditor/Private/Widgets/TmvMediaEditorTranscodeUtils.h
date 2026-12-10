// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

class FNotifyHook;
class FTmvMediaMessageContext;
class IStructureDataProvider;
class IStructureDetailsView;
class UMediaSource;
class UScriptStruct;
class UTmvMediaTranscodeList;
class UTmvMediaTranscodeJob;
struct FTmvMediaTranscodeListItem;

namespace UE::TmvMediaEditor::Transcode
{
	/** Enumerate all the derived struct. */
	TArray<const UScriptStruct*> GetAllDerivedStruct(const UScriptStruct* InBaseStruct);

	/** Helper function to create a struct detail view for transcode job details panel. */
	TSharedPtr<IStructureDetailsView> CreateStructureDetailView(const TSharedPtr<IStructureDataProvider>& InStructProvider, FNotifyHook* InNotifyHook);

	/**
	 * Build a job for the given item, including the editor-only tasks (making the output media source asset).
	 * Returns null if the job can't be built; the reasons are added to OutMessageContext.
	 */
	UTmvMediaTranscodeJob* MakeJob(const FTmvMediaTranscodeListItem* InJobItem, FTmvMediaMessageContext* OutMessageContext);

	/** Output of a job made from a media source asset. */
	enum class EMediaSourceTranscodeOutput : uint8
	{
		/** EXR image sequence, tiled with mips. */
		Exr,
		/** TMV video file. */
		Tmv
	};

	/**
	 * Sets up InOutJob to transcode InMediaSource to InOutput. The job is named after the asset. The output goes next to
	 * the media and is named after it: a sibling folder for an EXR sequence, a sibling file for a TMV file, with _2, _3...
	 * added when that name is taken on disk or by another job of InJobList (optional). A folder of image files is read
	 * directly for EXR output, unless the source uses settings only the media player applies (EXR layer, proxy, source
	 * color override); other media, and TMV output, go through a media
	 * player.
	 */
	void SetupMediaSourceJob(FTmvMediaTranscodeListItem& InOutJob, const UMediaSource& InMediaSource, EMediaSourceTranscodeOutput InOutput, const UTmvMediaTranscodeList* InJobList = nullptr);

	/** Sets up a new job; also gets the list the job was added to. */
	using FSetupNewJob = TFunction<void(FTmvMediaTranscodeListItem& /*InOutJob*/, const UTmvMediaTranscodeList& /*InJobList*/)>;

	/** Asks the open TMV Transcoder panel to add a new job, with its defaults, set up by the given function. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnNewJobRequested, const FSetupNewJob& /*InSetupJob*/);
	FOnNewJobRequested& OnNewJobRequested();
}
