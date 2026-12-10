// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerScriptingAsync.h"

#include "AssetRegistry/AssetData.h"
#include "AssetScriptingUtils.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Framework/Application/SlateApplication.h"
#include "IAssetTools.h"
#include "Misc/FrameRate.h"
#include "Misc/FrameTime.h"
#include "MovieScene.h"
#include "MovieSceneAnimMixerScriptingPermissions.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneBinding.h"
#include "MovieSceneSequence.h"
#include "ScopedTransaction.h"
#include "SequencerAsyncEvaluation.h"
#include "UObject/Package.h"

namespace UE::MovieSceneAnimMixerScripting
{
	void CompleteAfterEditorTick(UAsyncFunctionResult* Result, TUniqueFunction<void()>&& Complete)
	{
		if (!FSlateApplication::IsInitialized())
		{
			Complete();
			return;
		}
		UE::Sequencer::AfterWorldTick(Result, [Complete = MoveTemp(Complete)]() mutable -> UE::Sequencer::FAsyncCompletion
		{
			return MoveTemp(Complete);
		});
	}

	void CompleteAfterEditorTick(UAsyncFunctionResultVoid* Result)
	{
		CompleteAfterEditorTick(Result, [Result]()
		{
			Result->SetCompleted();
		});
	}

	FGuid FindOwningBinding(const UMovieSceneAnimationMixerTrack* Track, FString& OutError)
	{
		const UMovieSceneSequence* Sequence = Track ? Track->GetTypedOuter<UMovieSceneSequence>() : nullptr;
		const UMovieScene* MovieScene = Track ? Track->GetTypedOuter<UMovieScene>() : nullptr;
		if (!Sequence || !MovieScene || Sequence->GetMovieScene() != MovieScene)
		{
			OutError = TEXT("the animation mixer track has no owning sequence");
			return FGuid();
		}
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			if (Binding.GetTracks().Contains(Track))
			{
				return Binding.GetObjectGuid();
			}
		}
		OutError = TEXT("no object binding owns the animation mixer track");
		return FGuid();
	}

	bool CanReferenceAsset(const UMovieSceneAnimationMixerTrack* Track, const UObject* Asset, FString& OutError)
	{
		if (!IsValid(Asset))
		{
			OutError = TEXT("the asset is null or invalid");
			return false;
		}
		if (Asset->GetOutermost() == GetTransientPackage())
		{
			return true;
		}
		if (!Asset->IsAsset())
		{
			OutError = FString::Printf(TEXT("%s is not an asset"), *Asset->GetName());
			return false;
		}
		const FAssetData AssetData(Asset);
		if (!IAssetTools::Get().IsAssetVisible(AssetData))
		{
			OutError = FString::Printf(TEXT("the asset %s is not visible in this editor"), *Asset->GetName());
			return false;
		}
		FText FailureReason;
		if (!AssetScriptingUtils::PassesAssetReferenceFilter(Track->GetTypedOuter<UMovieSceneSequence>(), AssetData, &FailureReason))
		{
			OutError = FString::Printf(TEXT("the asset %s cannot be referenced by this sequence: %s"), *Asset->GetName(), *FailureReason.ToString());
			return false;
		}
		return true;
	}

	bool DisplayFrameToTick(const UMovieSceneAnimationMixerTrack* Track, int32 DisplayFrame, double DurationSeconds,
		FFrameNumber& OutTickFrame, FString& OutError)
	{
		const UMovieScene* MovieScene = Track ? Track->GetTypedOuter<UMovieScene>() : nullptr;
		if (!MovieScene)
		{
			OutError = TEXT("the animation mixer track has no owning sequence");
			return false;
		}
		const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
		const FFrameRate TickResolution = MovieScene->GetTickResolution();
		const double TickStart = DisplayRate.AsSeconds(FFrameTime(DisplayFrame)) * TickResolution.AsDecimal();
		const double TickEnd = TickStart + DurationSeconds * TickResolution.AsDecimal() + 1.0;
		if (TickStart < static_cast<double>(MIN_int32) || TickEnd > static_cast<double>(MAX_int32))
		{
			OutError = TEXT("the item would extend outside the supported frame range");
			return false;
		}
		OutTickFrame = FFrameRate::TransformTime(FFrameTime(DisplayFrame), DisplayRate, TickResolution).FloorToFrame();
		return true;
	}

	UObject* AddToLayer(
		UMovieSceneAnimationMixerTrack* Track,
		int32 LayerIndex,
		EMixerLayerItem Item,
		const FText& TransactionName,
		TFunctionRef<bool(FString& OutError)> CanCreate,
		TFunctionRef<UObject*(FString& OutError)> Create,
		FString& OutError)
	{
		if (!Private::IsTrackAccessible(Track, true, OutError))
		{
			return nullptr;
		}
		if (LayerIndex < 0 || LayerIndex > Track->GetLayers().Num())
		{
			OutError = TEXT("the layer index must be between zero and the layer count");
			return nullptr;
		}
		if (const UMovieSceneAnimationMixerLayer* Layer = Track->GetLayer(LayerIndex))
		{
			if (Item == EMixerLayerItem::Section && Layer->HasChildTrack())
			{
				OutError = TEXT("the layer holds a child track, which occupies the whole layer");
				return nullptr;
			}
			if (Item == EMixerLayerItem::ChildTrack && !Layer->IsEmpty())
			{
				OutError = TEXT("the layer is not empty, and a child track occupies the whole layer");
				return nullptr;
			}
		}
		if (!CanCreate(OutError))
		{
			return nullptr;
		}

		FScopedTransaction Transaction(TransactionName);
		Track->Modify();
		UObject* Added = Create(OutError);
		if (!Added)
		{
			Transaction.Cancel();
		}
		return Added;
	}
}
