// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineClippedEasing.h"
#include "Curves/CurveFloat.h"
#include "Generators/MovieSceneEasingCurves.h"
#include "Misc/AutomationTest.h"
#include "MovieSceneSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

// 1. Clip automatic easing from either end or both ends using linear, sine, cubic, and external curves.
// 2. Verify stable manual durations and preservation of the original easing contribution at subframes.
// 3. Clip each result again and compare against the original curve to verify repeated clipping remains stable.
// 4. Bound an infinite section and verify its previously ignored easing stays inactive.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineClippedEasingTest, "Animation.AnimGenOffline.Core.Data.ClippedEasing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineClippedEasingTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UMovieSceneFloatSection> Original(NewObject<UMovieSceneFloatSection>());
	Original->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(256)));
	Original->Easing.bManualEaseIn = false;
	Original->Easing.bManualEaseOut = false;
	Original->Easing.AutoEaseInDuration = 128;
	Original->Easing.AutoEaseOutDuration = 128;
	const EMovieSceneBuiltInEasing Types[] =
	{
		EMovieSceneBuiltInEasing::Linear,
		EMovieSceneBuiltInEasing::SinInOut,
		EMovieSceneBuiltInEasing::CubicIn
	};
	for (int32 FunctionIndex = 0; FunctionIndex <= UE_ARRAY_COUNT(Types); ++FunctionIndex)
	{
		if (FunctionIndex < UE_ARRAY_COUNT(Types))
		{
			UMovieSceneBuiltInEasingFunction* Function = NewObject<UMovieSceneBuiltInEasingFunction>(Original.Get());
			Function->Type = Types[FunctionIndex];
			Original->Easing.EaseIn = Function;
			Original->Easing.EaseOut = Function;
		}
		else
		{
			UMovieSceneEasingExternalCurve* Function = NewObject<UMovieSceneEasingExternalCurve>(Original.Get());
			Function->Curve = NewObject<UCurveFloat>(Function);
			Function->Curve->FloatCurve.AddKey(0.0f, 0.2f);
			Function->Curve->FloatCurve.AddKey(1.0f, 0.8f);
			Original->Easing.EaseIn = Function;
			Original->Easing.EaseOut = Function;
		}
		const TRange<FFrameNumber> SliceRanges[] =
		{
			TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(192)),
			TRange<FFrameNumber>(FFrameNumber(64), FFrameNumber(256)),
			TRange<FFrameNumber>(FFrameNumber(32), FFrameNumber(224))
		};
		for (const TRange<FFrameNumber>& SliceRange : SliceRanges)
		{
			TStrongObjectPtr<UMovieSceneFloatSection> Slice(DuplicateObject<UMovieSceneFloatSection>(Original.Get(), GetTransientPackage()));
			Slice->SetRange(SliceRange);
			UAnimGenOfflineClippedEasing::ApplyToSection(*Slice, Original->GetRange(), Original->Easing);
			TestTrue(TEXT("Resolved automatic durations become stable manual durations"), Slice->Easing.bManualEaseIn && Slice->Easing.bManualEaseOut);
			for (int32 Tick = Slice->GetInclusiveStartFrame().Value; Tick < Slice->GetExclusiveEndFrame().Value; ++Tick)
			{
				const FFrameTime Time(FFrameNumber(Tick), 0.25f);
				TestTrue(TEXT("Clipping preserves section easing at subframes"),
					FMath::IsNearlyEqual(Slice->EvaluateEasing(Time), Original->EvaluateEasing(Time), 1.e-5f));
			}
			const TRange<FFrameNumber> PreviousRange = Slice->GetRange();
			const FMovieSceneEasingSettings PreviousSettings = Slice->Easing;
			Slice->SetRange(TRange<FFrameNumber>(FFrameNumber(80), FFrameNumber(176)));
			UAnimGenOfflineClippedEasing::ApplyToSection(*Slice, PreviousRange, PreviousSettings);
			for (int32 Tick = 80; Tick < 176; ++Tick)
			{
				TestTrue(TEXT("Repeated clipping preserves the original nonlinear easing"),
					FMath::IsNearlyEqual(Slice->EvaluateEasing(FFrameNumber(Tick)), Original->EvaluateEasing(FFrameNumber(Tick)), 1.e-5f));
			}
		}
	}
	Original->SetRange(TRange<FFrameNumber>::All());
	TStrongObjectPtr<UMovieSceneFloatSection> Bounded(DuplicateObject<UMovieSceneFloatSection>(Original.Get(), GetTransientPackage()));
	Bounded->SetRange(TRange<FFrameNumber>(FFrameNumber(64), FFrameNumber(192)));
	UAnimGenOfflineClippedEasing::ApplyToSection(*Bounded, Original->GetRange(), Original->Easing);
	TestEqual(TEXT("Clipping infinite sections does not activate ignored easing"), Bounded->EvaluateEasing(FFrameNumber(100)), 1.0f);
	return true;
}

#endif
