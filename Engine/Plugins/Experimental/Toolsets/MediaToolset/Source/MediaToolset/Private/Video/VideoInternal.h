// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/Optional.h"
#endif

#include "MediaToolsetVideo/VideoFrameReader.h"

class UAsyncFunctionResult;

namespace UE::MediaToolset::Private
{
bool MakeSampleTimes(double Start, double End, double Duration, double FrameRate, int32 MaxFrames, TArray<double>& OutTimes, FString& OutError);

enum class EVideoOperation : uint8
{
	Info,
	Skim,
	Sample
};

void StartVideoRequest(
	const FString& FullPath,
	EVideoOperation Operation,
	double Start,
	double End,
	int32 MaxFrames,
	int32 MaxEdge,
	UAsyncFunctionResult* Result);

/** Where a video request's work runs once it has been admitted. */
enum class EVideoWorkerDispatch : uint8
{
	/** On a thread of its own. */
	Thread,
	/** On the calling thread, which is all a platform without threads can offer. */
	Inline,
#if WITH_DEV_AUTOMATION_TESTS
	/** Nowhere: no work is started. */
	None
#endif
};

#if WITH_DEV_AUTOMATION_TESTS
void SetVideoReaderFactoryForTesting(TFunction<TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader>()> Factory);

/**
 * Overrides where an admitted video request runs its work.
 *
 * An unset value follows the platform. The override exists because the alternatives are otherwise
 * reachable only on a host configured differently from the one running the tests.
 */
void SetVideoWorkerDispatchForTesting(TOptional<EVideoWorkerDispatch> Dispatch);
#endif
}
