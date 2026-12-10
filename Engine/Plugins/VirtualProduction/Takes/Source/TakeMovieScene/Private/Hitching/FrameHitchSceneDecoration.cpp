// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Hitching/FrameHitchSceneDecoration.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FrameHitchSceneDecoration)

TOptional<UE::TakeMovieScene::FFrameHitchData> UFrameHitchSceneDecoration::Evaluate(const FFrameTime& InFrameTime) const
{
	const TOptional<FTimecode> Target = TargetTimecode.Evaluate(InFrameTime);
	const TOptional<FTimecode> Actual = ActualTimecode.Evaluate(InFrameTime);
	return Target && Actual ? UE::TakeMovieScene::FFrameHitchData{ *Target, *Actual } : TOptional<UE::TakeMovieScene::FFrameHitchData>();
}
