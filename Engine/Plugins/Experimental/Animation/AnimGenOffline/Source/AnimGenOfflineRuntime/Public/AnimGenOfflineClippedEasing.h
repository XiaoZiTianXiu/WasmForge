// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Generators/MovieSceneEasingFunction.h"
#include "Math/Range.h"
#include "Misc/FrameNumber.h"
#include "UObject/Object.h"
#include "UObject/ScriptInterface.h"
#include "AnimGenOfflineClippedEasing.generated.h"

class UMovieSceneSection;
struct FMovieSceneEasingSettings;

// Keeps an authored easing function on its original timeline when its section is clipped.
UCLASS(Hidden, MinimalAPI)
class UAnimGenOfflineClippedEasing : public UObject, public IMovieSceneEasingFunction
{
	GENERATED_BODY()

public:
	virtual float Evaluate(float Interp) const override;

	// Call after changing the section range, with the range and settings from before the change.
	static ANIMGENOFFLINERUNTIME_API void ApplyToSection(UMovieSceneSection& Section,
		const TRange<FFrameNumber>& OriginalRange, const FMovieSceneEasingSettings& OriginalSettings);

private:
	static TScriptInterface<IMovieSceneEasingFunction> MakeShifted(UObject* Outer,
		const TScriptInterface<IMovieSceneEasingFunction>& OriginalFunction, float Offset);

	UPROPERTY()
	TScriptInterface<IMovieSceneEasingFunction> Source;

	UPROPERTY()
	float InterpolationOffset = 0.0f;
};
