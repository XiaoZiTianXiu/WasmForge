// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CaptureCancellableAsyncResult.h"

#include "MetaHumanDepthGeneratorTypes.h"

#include "MetaHumanDepthGeneratorAsyncResult.generated.h"

//~ The base class reflects the property literally named Value into the call's return on success. Lifecycle (root
//~ across the async gap, first-completion-wins), Cancel() and GetProgress() come from UCaptureCancellableAsyncResult.
/**
 * Pending result of GenerateFootageDepth: the created asset paths, frame directory and frame count on success.
 * Cancel() during frame generation stops the run, which then settles with an Error beginning [Canceled]. A cancel
 * that arrives after the last frame, while the assets are being created and saved, is too late: the call then succeeds.
 */
UCLASS()
class UMetaHumanGenerateDepthAsyncResult : public UCaptureCancellableAsyncResult
{
	GENERATED_BODY()

public:

	/** Success payload; unset on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Depth")
	FMetaHumanDepthGenerationResult Value;

	/** Completes successfully. Any thread. */
	bool SetValue(FMetaHumanDepthGenerationResult&& InValue);
};
