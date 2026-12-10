// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/ValueOrError.h"

#include "MetaHumanDepthGenerationTypes.h"

class UFootageCaptureData;

#define UE_API METAHUMANDEPTHGENERATOR_API

namespace UE::MetaHuman::DepthGeneration
{

/**
 * Checks the footage on its own, before any options have been gathered.
 *
 * Callers that present an options dialog use this to fail early rather than asking the user to fill
 * in settings for footage that can never be processed.
 */
UE_API TValueOrError<void, FDepthGenerationError> ValidateFootage(const UFootageCaptureData* InFootageCaptureData);

/**
 * Checks the footage together with a fully populated request. Called by GenerateDepth, and exposed
 * so a caller can validate a request without starting the run.
 */
UE_API TValueOrError<void, FDepthGenerationError> ValidateRequest(
	const UFootageCaptureData* InFootageCaptureData,
	const FDepthGenerationParameters& InParameters
);

/**
 * Generates depth images for the stereo pair on InFootageCaptureData, creates the resulting image
 * sequence and calibration assets, and assigns them to the footage capture data.
 *
 * This is the whole feature with no presentation attached: it opens no windows, shows no dialogs and
 * writes no notifications, so it is usable from an editor UI, from Blueprint API implementation, and from a headless
 * script API implementation alike. Progress reporting and cancellation are supplied by the caller through InCallbacks;
 * a default constructed FDepthGenerationCallbacks runs silently to completion.
 *
 * The footage capture data is only modified once every generated asset exists, so a failure leaves
 * the original capture data untouched.
 *
 * Callable from any thread. The call is synchronous and can take minutes, so a caller that must keep
 * the editor responsive should run it on a worker thread. Asset creation is marshalled to the game
 * thread internally.
 *
 * The callbacks in InCallbacks are invoked on the thread that called this function, not necessarily the
 * game thread. A worker thread caller is responsible for making its own callbacks safe: in particular,
 * Slate and FScopedSlowTask must not be touched from OnInitialized or OnProgress unless the caller
 * knows it is on the game thread.
 */
UE_API TValueOrError<FDepthGenerationResult, FDepthGenerationError> GenerateDepth(
	UFootageCaptureData* InFootageCaptureData,
	const FDepthGenerationParameters& InParameters,
	const FDepthGenerationCallbacks& InCallbacks = FDepthGenerationCallbacks()
);

} // namespace UE::MetaHuman::DepthGeneration

#undef UE_API
