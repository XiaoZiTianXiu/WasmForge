// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneToolsProjectSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneToolsProjectSettings)


UMovieSceneToolsProjectSettings::UMovieSceneToolsProjectSettings()
	: DefaultStartTime(0.f)
	, DefaultDuration(5.f)
	, SubsequenceDirectory(TEXT("subsequences"))
	, ShotDirectory(TEXT("shots"))
	, SubsequencePrefix(TEXT("subsequence"))
	, ShotPrefix(TEXT("shot"))
	, FirstShotNumber(10)
	, ShotIncrement(10)
	, ShotNumDigits(4)
	, TakeNumDigits(2)
	, FirstTakeNumber(1)
	, TakeSeparator(TEXT("_"))
{ }
