// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/Color.h"
#include "Misc/FrameNumber.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"

class ISequencer;
class UTimePosingData;

namespace UE::AIE::TimePosing
{
	/** @return the Time Posing data when Time Posing is active on InSequencer, else nullptr. */
	SEQUENCERANIMTOOLS_API const UTimePosingData* FindActiveTimePosingData(const TSharedPtr<ISequencer>& InSequencer);

	/**
	 * Time Posing display color at InFrame (focused local ticks): the Center color in the full-weight band,
	 * and the timeline background (theme Panel color) blended toward the Falloff color by the exact weight
	 * in the falloff bands. Keeps InNormalColor's alpha. Unset outside the window.
	 */
	SEQUENCERANIMTOOLS_API TOptional<FLinearColor> GetTimePosingColor(const UTimePosingData& InData, FFrameNumber InFrame, const FLinearColor& InNormalColor);

	/** Hash of everything GetTimePosingColor depends on for InSequencer; 0 when Time Posing is inactive. */
	SEQUENCERANIMTOOLS_API uint32 GetTimePosingColorHash(const TSharedPtr<ISequencer>& InSequencer);
}
