// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"

#include "UAFLayerInputCacheTests.generated.h"

namespace UE::UAF::Tests::LayerInputCache
{
	// Pushes a new pose and records it under MarkerId, so a test can tell which pose a reader got
	USTRUCT(meta = (Hidden))
	struct FUAFTestMarkerPoseNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		UPROPERTY()
		int32 MarkerId = 0;

		virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	// Records the pose its child produced under RecordId and passes it through
	USTRUCT(meta = (Hidden))
	struct FUAFTestRecordPoseNodeDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

		UPROPERTY()
		int32 RecordId = 0;

		virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	// Evaluates First, then Second, and outputs the pose of First.
	// Stands in for content that evaluates its input after another child, e.g. an override slot blending back to its fallback.
	USTRUCT(meta = (Hidden))
	struct FUAFTestTwoChildNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		UPROPERTY()
		FUAFAnimNodeDescEx First;

		UPROPERTY()
		FUAFAnimNodeDescEx Second;

		virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};
}
