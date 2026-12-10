// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MixedControlRigBakeProvider.h"

#include "BakeToControlRigHelper.h"
#include "ControlRigAssetReference.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "Exporters/AnimSeqExportOption.h"
#include "ISequencer.h"
#include "Misc/ScopeExit.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"

namespace UE::MovieScene::MixedControlRigBake
{
	// Adapt the generic ChildTrackFactory to the CR-specific type the bake helpers expect.
	TFunction<UMovieSceneControlRigParameterTrack*(UMovieScene*)> MakeTrackFactory(const FAnimMixerBakeMenuParams& Params)
	{
		return [ChildTrackFactory = Params.ChildTrackFactory](UMovieScene* MovieScene) -> UMovieSceneControlRigParameterTrack*
		{
			UMovieSceneTrack* Track = ChildTrackFactory ? ChildTrackFactory(MovieScene, UMovieSceneControlRigParameterTrack::StaticClass()) : nullptr;
			return Cast<UMovieSceneControlRigParameterTrack>(Track);
		};
	}

	UE::ControlRig::FPopulateAnimSequenceDelegate MakePopulateDelegate(const FAnimMixerBakeMenuParams& Params)
	{
		UE::ControlRig::FPopulateAnimSequenceDelegate PopulateDelegate;
		PopulateDelegate.BindLambda(
			[PopulateFn = Params.PopulateAnimSequence]
			(UAnimSequence* AnimSeq, UAnimSeqExportOption* Opts, USkeletalMeshComponent* Mesh) -> bool
			{
				return PopulateFn.Execute(AnimSeq, Opts, Mesh);
			});
		return PopulateDelegate;
	}

	// Activates FControlRigEditMode with the baked rig, then calls the caller's generic OnComplete.
	void CompleteBake(const FAnimMixerBakeMenuParams& Params, const UE::ControlRig::FBakeToControlRigResult& Result)
	{
		if (Result.bSuccess && Result.ControlRig && Params.Sequencer)
		{
			FControlRigEditMode* ControlRigEditMode = static_cast<FControlRigEditMode*>(
				GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
			if (!ControlRigEditMode)
			{
				GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
				ControlRigEditMode = static_cast<FControlRigEditMode*>(
					GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
			}
			if (ControlRigEditMode)
			{
				ControlRigEditMode->AddControlRigObject(Result.ControlRig, Params.Sequencer);
			}
		}

		if (Params.OnComplete)
		{
			Params.OnComplete(Result.Track, Result.ControlRig, Result.bSuccess);
		}
	}
}

void FMixedControlRigBakeProvider::BuildBakeToControlRigMenuSection(
	FMenuBuilder& MenuBuilder,
	const FAnimMixerBakeMenuParams& Params)
{
	using namespace UE::MovieScene::MixedControlRigBake;

	if (!Params.Skeleton)
	{
		return;
	}

	// Build a submenu label matching the verb the caller wants displayed ("Bake Layer to Control Rig" etc.).
	FText SubmenuLabelOverride;
	if (!Params.EntryLabelVerb.IsEmpty())
	{
		SubmenuLabelOverride = FText::Format(
			NSLOCTEXT("MixedControlRigBakeProvider", "BakeToControlRigFmt", "{0} to Control Rig"),
			Params.EntryLabelVerb);
	}

	// Delegate to the ControlRigEditor bake helper
	UE::ControlRig::BuildBakeToControlRigMenu(
		MenuBuilder,
		Params.Skeleton,
		MakePopulateDelegate(Params),
		Params.Sequencer,
		Params.ObjectBinding,
		Params.BoundObject,
		Params.SkelMeshComp,
		MakeTrackFactory(Params),
		[Params](const UE::ControlRig::FBakeToControlRigResult& Result)
		{
			CompleteBake(Params, Result);
		},
		SubmenuLabelOverride);
}

UMovieSceneTrack* FMixedControlRigBakeProvider::BakeToControlRig(
	const FAnimMixerBakeMenuParams& Params,
	UObject* ControlRigAsset,
	FText* OutError)
{
	using namespace UE::MovieScene::MixedControlRigBake;

	const FControlRigAssetStrongReference AssetReference(ControlRigAsset);
	if (!AssetReference.IsValid())
	{
		if (OutError)
		{
			*OutError = NSLOCTEXT("MixedControlRigBakeProvider", "NotAControlRig", "The asset is not a Control Rig.");
		}
		return nullptr;
	}
	if (!Params.PopulateAnimSequence.IsBound())
	{
		if (OutError)
		{
			*OutError = NSLOCTEXT("MixedControlRigBakeProvider", "NoPopulateAnimSequence", "No function was given to sample the mixer's animation.");
		}
		return nullptr;
	}

	UAnimSeqExportOption* ExportOptions = NewObject<UAnimSeqExportOption>(GetTransientPackage(), NAME_None);
	ON_SCOPE_EXIT
	{
		ExportOptions->MarkAsGarbage();
	};
	ExportOptions->bTransactRecording = false;
	if (Params.Sequencer)
	{
		ExportOptions->CustomDisplayRate = Params.Sequencer->GetFocusedDisplayRate();
	}

	const UE::ControlRig::FBakeToControlRigResult Result = UE::ControlRig::BakeToControlRig(
		AssetReference, Params.Sequencer, Params.BoundObject, Params.SkelMeshComp, Params.Skeleton,
		MakePopulateDelegate(Params), MakeTrackFactory(Params), ExportOptions);
	CompleteBake(Params, Result);

	if (!Result.bSuccess)
	{
		if (OutError)
		{
			*OutError = NSLOCTEXT("MixedControlRigBakeProvider", "BakeFailed", "The Control Rig could not be baked from the mixer's animation.");
		}
		return nullptr;
	}
	return Result.Track;
}
