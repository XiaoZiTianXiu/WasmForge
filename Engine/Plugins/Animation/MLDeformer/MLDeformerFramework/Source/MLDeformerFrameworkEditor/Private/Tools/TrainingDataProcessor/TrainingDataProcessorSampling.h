// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/ParallelFor.h"
#include "Containers/ArrayView.h"
#include "Math/Transform.h"

class UAnimSequence;
class USkeleton;

namespace UE::MLDeformer::TrainingDataProcessor
{
	/** Sample sequence frames in order with independent retarget caches for each task. */
	void SampleAnimationFrames(
		const UAnimSequence& AnimSequence,
		const USkeleton& Skeleton,
		TArrayView<FTransform3f> OutTransforms,
		EParallelForFlags Flags = EParallelForFlags::None);
}
