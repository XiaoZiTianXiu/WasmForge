// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneRootMotionDecorationExtensions.h"

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Containers/UnrealString.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneSection.h"
#include "MovieSceneAnimMixerScriptingAsync.h"
#include "MovieSceneAnimMixerScriptingPermissions.h"
#include "MovieSceneRootMotionDecorationEvaluation.h"
#include "SequencerAsyncEvaluation.h"

UAsyncFunctionResultVoid* UMovieSceneRootMotionDecorationExtensions::SetBoneMatchAsync(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	UMovieSceneSection* TargetSection,
	FName BoneName,
	UMovieSceneSection* ReferenceSection,
	EBoneMatchTimeMode TimeMode,
	bool bMatchLocationX,
	bool bMatchLocationY,
	bool bMatchLocationZ,
	bool bMatchRotationX,
	bool bMatchRotationY,
	bool bMatchRotationZ,
	EBoneMatchRotationReference RotationReference)
{
	using namespace UE::AsyncFunctionResult;
	if (!Settings || !TargetSection || BoneName.IsNone())
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("SetBoneMatch requires settings, a target section, and a non-empty bone name."));
	}
	if (FString AccessError; !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(Settings, true, AccessError)
		|| !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(TargetSection, true, AccessError)
		|| (ReferenceSection && !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(ReferenceSection, false, AccessError)))
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(AccessError);
	}
	if (Settings->GetTypedOuter<UMovieSceneSection>() != TargetSection)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("SetBoneMatch: Settings must be the Root Motion Settings decoration of TargetSection"));
	}
	if (FString MatchError; !UE::MovieSceneAnimMixerScripting::Private::TrySetBoneMatch(Settings, TargetSection, BoneName, ReferenceSection,
		TimeMode, bMatchLocationX, bMatchLocationY, bMatchLocationZ, bMatchRotationX, bMatchRotationY, bMatchRotationZ, RotationReference, MatchError))
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(MatchError);
	}
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* UMovieSceneRootMotionDecorationExtensions::ClearBoneMatchAsync(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	UMovieSceneSection* Section)
{
	using namespace UE::AsyncFunctionResult;
	if (!Settings || !Section)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("ClearBoneMatch requires settings and a section."));
	}
	if (FString AccessError; !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(Settings, true, AccessError)
		|| !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(Section, true, AccessError))
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(AccessError);
	}
	if (Settings->GetTypedOuter<UMovieSceneSection>() != Section)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("ClearBoneMatch: Settings must be the Root Motion Settings decoration of Section"));
	}
	if (FString ClearError; !UE::MovieSceneAnimMixerScripting::Private::TryClearBoneMatch(Settings, Section, ClearError))
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(ClearError);
	}
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* UMovieSceneRootMotionDecorationExtensions::RecenterRootTransformAsync(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	UMovieSceneSection* Section)
{
	using namespace UE::AsyncFunctionResult;
	if (!Settings || !Section)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("RecenterRootTransform requires settings and a section."));
	}
	if (FString AccessError; !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(Settings, true, AccessError)
		|| !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(Section, true, AccessError))
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(AccessError);
	}
	if (Settings->GetTypedOuter<UMovieSceneSection>() != Section)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("RecenterRootTransform: Settings must be the Root Motion Settings decoration of Section"));
	}
	if (FString RecenterError; !UE::MovieSceneAnimMixerScripting::Private::TryRecenterRootTransform(Settings, Section, RecenterError))
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(RecenterError);
	}
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* UMovieSceneRootMotionDecorationExtensions::MoveRootAsync(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	UMovieSceneSection* Section,
	FVector WorldTranslation)
{
	using namespace UE::AsyncFunctionResult;
	if (!Settings || !Section)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("MoveRoot requires settings and a section."));
	}
	if (FString AccessError; !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(Settings, true, AccessError)
		|| !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(Section, true, AccessError))
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(AccessError);
	}
	if (Settings->GetTypedOuter<UMovieSceneSection>() != Section)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("MoveRoot: Settings must be the Root Motion Settings decoration of Section"));
	}
	if (FString MoveError; !UE::MovieSceneAnimMixerScripting::Private::TryMoveRoot(Settings, Section, WorldTranslation, MoveError))
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(MoveError);
	}
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* UMovieSceneRootMotionDecorationExtensions::SetRootTransformModeAsync(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	EMovieSceneRootMotionTransformMode Mode)
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (!Settings)
	{
		Result->SetError(TEXT("SetRootTransformMode requires settings."));
		return Result;
	}
	if (FString AccessError; !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(Settings, true, AccessError))
	{
		Result->SetError(AccessError);
		return Result;
	}
	if (FString ModeError; !UE::MovieSceneAnimMixerScripting::Private::TrySetRootTransformMode(Settings, Mode, ModeError))
	{
		Result->SetError(ModeError);
		return Result;
	}
	UE::MovieSceneAnimMixerScripting::CompleteAfterEditorTick(Result);
	return Result;
}

UMovieSceneBoneMatchDiagnosticsAsyncResult* UMovieSceneRootMotionDecorationExtensions::ComputeBoneMatchDiagnosticsAsync(
	UMovieSceneSection* TargetSection,
	FName BoneName,
	UMovieSceneSection* ReferenceSection,
	EBoneMatchTimeMode TimeMode,
	bool bMatchLocationX,
	bool bMatchLocationY,
	bool bMatchLocationZ,
	bool bMatchRotationX,
	bool bMatchRotationY,
	bool bMatchRotationZ,
	EBoneMatchRotationReference RotationReference)
{
	using namespace UE::AsyncFunctionResult;
	if (!TargetSection || BoneName.IsNone())
	{
		return MakeErrorResult<UMovieSceneBoneMatchDiagnosticsAsyncResult>(TEXT("ComputeBoneMatchDiagnostics requires a target section and a non-empty bone name."));
	}
	if (FString AccessError; !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(TargetSection, false, AccessError)
		|| (ReferenceSection && !UE::MovieSceneAnimMixerScripting::Private::IsDecorationObjectAccessible(ReferenceSection, false, AccessError)))
	{
		return MakeErrorResult<UMovieSceneBoneMatchDiagnosticsAsyncResult>(AccessError);
	}
	// Validates now so an unusable request fails immediately; the value itself is computed after the world tick,
	// once edits made before this call have reached the evaluated state.
	FMovieSceneBoneMatchDiagnostics Validation;
	if (FString EvaluationError; !UE::MovieSceneAnimMixerScripting::Private::TryComputeBoneMatchDiagnostics(TargetSection, BoneName,
		ReferenceSection, TimeMode, bMatchLocationX, bMatchLocationY, bMatchLocationZ, bMatchRotationX, bMatchRotationY, bMatchRotationZ,
		RotationReference, Validation, EvaluationError))
	{
		return MakeErrorResult<UMovieSceneBoneMatchDiagnosticsAsyncResult>(EvaluationError);
	}
	// An invalid match is a completed diagnostic: its validity flags and partial transforms describe why.
	const TWeakObjectPtr<UMovieSceneSection> WeakTargetSection(TargetSection);
	const TWeakObjectPtr<UMovieSceneSection> WeakReferenceSection(ReferenceSection);
	const bool bHasReferenceSection = ReferenceSection != nullptr;
	UMovieSceneBoneMatchDiagnosticsAsyncResult* Result = NewObject<UMovieSceneBoneMatchDiagnosticsAsyncResult>();
	UE::Sequencer::AfterWorldTick(Result,
		[Result, WeakTargetSection, WeakReferenceSection, bHasReferenceSection, BoneName, TimeMode, bMatchLocationX, bMatchLocationY, bMatchLocationZ,
			bMatchRotationX, bMatchRotationY, bMatchRotationZ, RotationReference]() -> UE::Sequencer::FAsyncCompletion
	{
		FMovieSceneBoneMatchDiagnostics Value;
		FString Error;
		UMovieSceneSection* Section = WeakTargetSection.Get();
		if (!Section)
		{
			Error = TEXT("ComputeBoneMatchDiagnostics: the target section was destroyed before evaluation");
		}
		else if (bHasReferenceSection && !WeakReferenceSection.IsValid())
		{
			Error = TEXT("ComputeBoneMatchDiagnostics: the reference section was destroyed before evaluation");
		}
		else
		{
			UE::MovieSceneAnimMixerScripting::Private::TryComputeBoneMatchDiagnostics(Section, BoneName, WeakReferenceSection.Get(),
				TimeMode, bMatchLocationX, bMatchLocationY, bMatchLocationZ, bMatchRotationX, bMatchRotationY, bMatchRotationZ,
				RotationReference, Value, Error);
		}
		return [Result, Value = MoveTemp(Value), Error = MoveTemp(Error)]() mutable
		{
			if (Error.IsEmpty())
			{
				Result->SetValue(MoveTemp(Value));
			}
			else
			{
				Result->SetError(Error);
			}
		};
	});
	return Result;
}

UMovieSceneMixerPoseAsyncResult* UMovieSceneRootMotionDecorationExtensions::EvaluateMixerPoseAsync(
	UMovieSceneAnimationMixerTrack* Track,
	double Frame,
	const TArray<FName>& BoneNames,
	const TArray<UMovieSceneSection*>& IncludeOnlySections,
	const TArray<UMovieSceneSection*>& ExcludeSections,
	int32 MaxRow,
	bool bSkipRootMotionConversion)
{
	using namespace UE::AsyncFunctionResult;
	if (!Track)
	{
		return MakeErrorResult<UMovieSceneMixerPoseAsyncResult>(TEXT("EvaluateMixerPose requires a mixer track."));
	}
	if (FString AccessError; !UE::MovieSceneAnimMixerScripting::Private::IsTrackAccessible(Track, false, AccessError))
	{
		return MakeErrorResult<UMovieSceneMixerPoseAsyncResult>(AccessError);
	}
	if (IncludeOnlySections.Contains(nullptr))
	{
		return MakeErrorResult<UMovieSceneMixerPoseAsyncResult>(TEXT("EvaluateMixerPose: IncludeOnlySections contains a null section"));
	}
	// Validates now so an unusable request fails immediately; the pose itself is evaluated after the world tick,
	// once edits made before this call have reached the evaluated state.
	FMovieSceneMixerPoseScriptingResult Validation;
	if (FString EvaluationError; !UE::MovieSceneAnimMixerScripting::Private::TryEvaluateMixerPose(Track, Frame, BoneNames,
		IncludeOnlySections, ExcludeSections, MaxRow, bSkipRootMotionConversion, Validation, EvaluationError))
	{
		return MakeErrorResult<UMovieSceneMixerPoseAsyncResult>(EvaluationError);
	}
	// An empty evaluation is a completed result with bIsValid false.
	const TWeakObjectPtr<UMovieSceneAnimationMixerTrack> WeakTrack(Track);
	TArray<TWeakObjectPtr<UMovieSceneSection>> WeakIncludeOnlySections;
	for (UMovieSceneSection* Section : IncludeOnlySections)
	{
		if (Section)
		{
			WeakIncludeOnlySections.Add(Section);
		}
	}
	TArray<TWeakObjectPtr<UMovieSceneSection>> WeakExcludeSections;
	for (UMovieSceneSection* Section : ExcludeSections)
	{
		if (Section)
		{
			WeakExcludeSections.Add(Section);
		}
	}
	UMovieSceneMixerPoseAsyncResult* Result = NewObject<UMovieSceneMixerPoseAsyncResult>();
	UE::Sequencer::AfterWorldTick(Result,
		[Result, WeakTrack, Frame, BoneNames, WeakIncludeOnlySections = MoveTemp(WeakIncludeOnlySections),
			WeakExcludeSections = MoveTemp(WeakExcludeSections), MaxRow, bSkipRootMotionConversion]() -> UE::Sequencer::FAsyncCompletion
	{
		FMovieSceneMixerPoseScriptingResult Value;
		FString Error;
		UMovieSceneAnimationMixerTrack* LiveTrack = WeakTrack.Get();
		if (!LiveTrack)
		{
			Error = TEXT("EvaluateMixerPose: the track was destroyed before evaluation");
		}
		else
		{
			// A destroyed include-only section must not shrink the filter: an empty filter evaluates every section.
			TArray<UMovieSceneSection*> IncludeOnly;
			for (const TWeakObjectPtr<UMovieSceneSection>& Section : WeakIncludeOnlySections)
			{
				if (!Section.IsValid())
				{
					Error = TEXT("EvaluateMixerPose: an include-only section was destroyed before evaluation");
					break;
				}
				IncludeOnly.Add(Section.Get());
			}
			if (Error.IsEmpty())
			{
				TArray<UMovieSceneSection*> Exclude;
				for (const TWeakObjectPtr<UMovieSceneSection>& Section : WeakExcludeSections)
				{
					if (UMovieSceneSection* LiveSection = Section.Get())
					{
						Exclude.Add(LiveSection);
					}
				}
				UE::MovieSceneAnimMixerScripting::Private::TryEvaluateMixerPose(LiveTrack, Frame, BoneNames, IncludeOnly, Exclude,
					MaxRow, bSkipRootMotionConversion, Value, Error);
			}
		}
		return [Result, Value = MoveTemp(Value), Error = MoveTemp(Error)]() mutable
		{
			if (Error.IsEmpty())
			{
				Result->SetValue(MoveTemp(Value));
			}
			else
			{
				Result->SetError(Error);
			}
		};
	});
	return Result;
}

