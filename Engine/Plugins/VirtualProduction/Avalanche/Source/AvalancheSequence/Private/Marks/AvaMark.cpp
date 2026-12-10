// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Marks/AvaMark.h"
#include "MovieScene.h"

FAvaMark::FAvaMark(const FMovieSceneMarkedFrame& InMarkedFrame)
	: Label(InMarkedFrame.Label)
	, Frames({ InMarkedFrame.GetStartFrame().Value })
{
}

FAvaMark::FAvaMark(const FString& InLabel)
	: Label(InLabel)
{
}

FAvaMark::FAvaMark(const FStringView& InLabel)
	: Label(InLabel)
{
}

void FAvaMark::CopyFromMark(const FAvaMark& InOther)
{
	FString OriginalLabel = MoveTemp(Label);
	TArray<int32> OriginalFrames = MoveTemp(Frames);

	*this = InOther;

	Label  = MoveTemp(OriginalLabel);
	Frames = MoveTemp(OriginalFrames);
}
