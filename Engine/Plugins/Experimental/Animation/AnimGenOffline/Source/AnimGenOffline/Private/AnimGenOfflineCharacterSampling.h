// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/Transform.h"
#include "Misc/FrameNumber.h"

class ISequencer;
class UAnimGenOfflineGeneratorSection;
class FText;

namespace UE::AnimGenOffline
{
	bool SampleCharacterRigPoses(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer,
		TConstArrayView<FFrameNumber> Ticks, TArray<FTransform>& OutComponentTransforms,
		TArray<FTransform>& OutComponentPoses, TArray<FName>& OutBoneNames, FText& OutError);
}
