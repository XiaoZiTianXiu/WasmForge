// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerTargetExtensions.h"

#include "AnimMixerEditorBusUtils.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "MovieSceneAnimBusSection.h"
#include "MovieSceneAnimMixerScriptingAsync.h"
#include "MovieSceneAnimMixerScriptingErrors.h"
#include "MovieSceneAnimMixerScriptingPermissions.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneMixedAnimationTarget.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerTargetExtensions)

#define LOCTEXT_NAMESPACE "MovieSceneAnimMixerTargetExtensions"

namespace UE::MovieSceneAnimMixerScripting::Private
{
	/** The active Sequencer, which bus checks consult when it shows the track's sequence. */
	TSharedPtr<ISequencer> GetBusCheckSequencer()
	{
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		return Sequencer && Sequencer->GetRootMovieSceneSequence() ? Sequencer : nullptr;
	}
}

FInstancedStruct UMovieSceneAnimMixerTargetExtensions::GetMixedAnimationTarget(UMovieSceneAnimationMixerTrack* Track)
{
	using namespace UE::MovieSceneAnimMixerScripting::Private;
	if (!CheckTrackAccess(Track, false))
	{
		return FInstancedStruct();
	}

	FInstancedStruct Result;
	const UScriptStruct* TargetType = Track->MixedAnimationTarget.GetScriptStruct();
	if (TargetType && TargetType != FMovieSceneMixedAnimationTarget::StaticStruct())
	{
		Result.InitializeAs(TargetType, Track->MixedAnimationTarget.GetMemory());
	}
	return Result;
}

UAsyncFunctionResultVoid* UMovieSceneAnimMixerTargetExtensions::SetMixedAnimationTargetAsync(UMovieSceneAnimationMixerTrack* Track, const FInstancedStruct& Target)
{
	using namespace UE::MovieSceneAnimMixerScripting::Private;
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (FString AccessError; !IsTrackAccessible(Track, true, AccessError))
	{
		Result->SetError(AccessError);
		return Result;
	}

	TInstancedStruct<FMovieSceneMixedAnimationTarget> NewTarget;
	if (const UScriptStruct* TargetType = Target.GetScriptStruct())
	{
		if (!TargetType->IsChildOf(FMovieSceneMixedAnimationTarget::StaticStruct()) || TargetType->HasMetaData(TEXT("Hidden")))
		{
			Result->SetError(FString::Printf(TEXT("SetMixedAnimationTarget: %s is not an animation mixer target"), *TargetType->GetName()));
			return Result;
		}
		NewTarget.InitializeAsScriptStruct(TargetType, Target.GetMemory());
	}
	else
	{
		NewTarget.InitializeAs<FMovieSceneMixedAnimationTarget>();
	}

	{
		FScopedTransaction Transaction(LOCTEXT("SetMixedAnimationTarget", "Set Animation Mixer Target"));
		FText Error;
		if (!AnimMixerEditorBusUtils::SetMixedAnimationTarget(*Track, MoveTemp(NewTarget), GetBusCheckSequencer().Get(), &Error)) //-V522
		{
			Transaction.Cancel();
			Result->SetError(FString::Printf(TEXT("SetMixedAnimationTarget: %s"), *Error.ToString()));
			return Result;
		}
	}
	UE::MovieSceneAnimMixerScripting::CompleteAfterEditorTick(Result);
	return Result;
}

TArray<FName> UMovieSceneAnimMixerTargetExtensions::GetBusNames(UMovieSceneAnimationMixerTrack* Track)
{
	using namespace UE::MovieSceneAnimMixerScripting::Private;
	if (!CheckTrackAccess(Track, false))
	{
		return {};
	}
	return AnimMixerEditorBusUtils::GatherBusNamesFromTracks(
		AnimMixerEditorBusUtils::GatherMixerTracksForSameObject(Track, GetBusCheckSequencer().Get()));
}

UMovieSceneAnimBusSectionAsyncResult* UMovieSceneAnimMixerTargetExtensions::AddBusSectionAsync(UMovieSceneAnimationMixerTrack* Track, int32 LayerIndex, FName BusName)
{
	using namespace UE::MovieSceneAnimMixerScripting;
	return AddToLayerAsync<UMovieSceneAnimBusSectionAsyncResult, UMovieSceneAnimBusSection>(TEXT("AddBusSection"), Track, LayerIndex,
		EMixerLayerItem::Section, LOCTEXT("AddBusSection", "Add Bus Section"),
		[BusName](FString& OutError)
		{
			if (BusName.IsNone())
			{
				OutError = TEXT("the bus name must not be empty");
				return false;
			}
			return true;
		},
		[Track, LayerIndex, BusName](FString& OutError) -> UMovieSceneAnimBusSection*
		{
			FText Error;
			UMovieSceneAnimBusSection* Section = AnimMixerEditorBusUtils::AddBusSection(Track, LayerIndex, BusName, Private::GetBusCheckSequencer().Get(), &Error);
			if (!Section)
			{
				OutError = Error.ToString();
			}
			return Section;
		});
}

UAsyncFunctionResultVoid* UMovieSceneAnimMixerTargetExtensions::SetBusSectionBusAsync(UMovieSceneAnimBusSection* Section, FName BusName)
{
	using namespace UE::MovieSceneAnimMixerScripting::Private;
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (!Section)
	{
		Result->SetError(TEXT("SetBusSectionBus: cannot change a null bus section"));
		return Result;
	}
	UMovieSceneAnimationMixerTrack* Track = Section->GetTypedOuter<UMovieSceneAnimationMixerTrack>();
	if (FString AccessError; !IsTrackAccessible(Track, true, AccessError))
	{
		Result->SetError(AccessError);
		return Result;
	}
	if (!Track->GetAllSections().Contains(Section))
	{
		Result->SetError(TEXT("SetBusSectionBus: the section is not on its animation mixer track"));
		return Result;
	}
	if (BusName.IsNone())
	{
		Result->SetError(TEXT("SetBusSectionBus: the bus name must not be empty"));
		return Result;
	}

	if (Section->BusName != BusName)
	{
		FScopedTransaction Transaction(LOCTEXT("ChangeBusName", "Change Bus Name"));
		FText Error;
		if (!AnimMixerEditorBusUtils::SetBusSectionBus(*Section, BusName, GetBusCheckSequencer().Get(), &Error))
		{
			Transaction.Cancel();
			Result->SetError(FString::Printf(TEXT("SetBusSectionBus: %s"), *Error.ToString()));
			return Result;
		}
	}
	UE::MovieSceneAnimMixerScripting::CompleteAfterEditorTick(Result);
	return Result;
}

#undef LOCTEXT_NAMESPACE
