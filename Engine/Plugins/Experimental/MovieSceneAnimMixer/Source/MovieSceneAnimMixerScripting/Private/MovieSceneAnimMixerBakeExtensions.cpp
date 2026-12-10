// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerBakeExtensions.h"

#include "AnimMixerBakeHelper.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "AssetScriptingUtils.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Exporters/AnimSeqExportOption.h"
#include "IAssetTools.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/PackageName.h"
#include "MovieSceneAnimMixerScriptingAsync.h"
#include "MovieSceneAnimMixerScriptingPermissions.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneRootMotionDecorationEvaluation.h"
#include "MovieSceneSequence.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerBakeExtensions)

#define LOCTEXT_NAMESPACE "MovieSceneAnimMixerBakeExtensions"

namespace UE::MovieSceneAnimMixerScripting::Private
{
	/** The active Sequencer when it is focused on the track's sequence, or null with the reason in OutError. */
	TSharedPtr<ISequencer> GetBakeSequencer(UMovieSceneAnimationMixerTrack* Track, const TCHAR* CallerName, FString& OutError)
	{
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		if (!Sequencer || Sequencer->GetFocusedMovieSceneSequence() != Track->GetTypedOuter<UMovieSceneSequence>())
		{
			OutError = FString::Printf(TEXT("%s: the track's sequence must be the one focused in Sequencer"), CallerName);
			return nullptr;
		}
		return Sequencer;
	}

	bool CheckLayerRange(const UMovieSceneAnimationMixerTrack* Track, int32 FirstLayer, int32 LastLayer, const TCHAR* CallerName, FString& OutError)
	{
		const bool bWholeTrack = FirstLayer == INDEX_NONE && LastLayer == INDEX_NONE;
		if (!bWholeTrack && (FirstLayer < 0 || FirstLayer > LastLayer || !Track->GetLayers().IsValidIndex(LastLayer)))
		{
			OutError = FString::Printf(TEXT("%s: FirstLayer and LastLayer must both be -1 for the whole track, or a run of existing layers with FirstLayer <= LastLayer"), CallerName);
			return false;
		}
		return true;
	}
}

UAsyncFunctionResultVoid* UMovieSceneAnimMixerBakeExtensions::BakeToAnimSequenceAsync(
	UMovieSceneAnimationMixerTrack* Track,
	UAnimSequence* AnimSequence,
	UAnimSeqExportOption* ExportOptions,
	int32 FirstLayer,
	int32 LastLayer)
{
	using namespace UE::MovieSceneAnimMixerScripting::Private;
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	FString Error;
	if (!IsTrackAccessible(Track, false, Error) || !CheckLayerRange(Track, FirstLayer, LastLayer, TEXT("BakeToAnimSequence"), Error))
	{
		Result->SetError(Error);
		return Result;
	}
	if (!IsValid(AnimSequence) || !AnimSequence->IsAsset())
	{
		Result->SetError(TEXT("BakeToAnimSequence: the anim sequence must be a valid asset"));
		return Result;
	}
	IAssetTools& AssetTools = IAssetTools::Get();
	if (!AssetTools.IsAssetVisible(FAssetData(AnimSequence))
		|| !AssetTools.AllPassWritableFolderFilter({ FPackageName::GetLongPackagePath(AnimSequence->GetOutermost()->GetName()) }))
	{
		Result->SetError(TEXT("BakeToAnimSequence: the anim sequence is not in a folder this editor can write to"));
		return Result;
	}

	const TSharedPtr<ISequencer> Sequencer = GetBakeSequencer(Track, TEXT("BakeToAnimSequence"), Error);
	USkeletalMeshComponent* SkeletalMesh = Sequencer ? FindBoundSkeletalMesh(*Sequencer, Track) : nullptr;
	if (!Sequencer)
	{
		Result->SetError(Error);
		return Result;
	}
	const USkeleton* MeshSkeleton = SkeletalMesh && SkeletalMesh->GetSkeletalMeshAsset() ? SkeletalMesh->GetSkeletalMeshAsset()->GetSkeleton() : nullptr;
	if (!MeshSkeleton)
	{
		Result->SetError(TEXT("BakeToAnimSequence: the track's binding has no skeletal mesh with a skeleton"));
		return Result;
	}
	const USkeleton* SequenceSkeleton = AnimSequence->GetSkeleton();
	// IsCompatibleForEditor passes every skeleton when the Persona option to allow incompatible skeletons is on,
	// so also require the bones to line up; baking onto a skeleton without the mesh's bones asserts in compression.
	if (!SequenceSkeleton
		|| (SequenceSkeleton != MeshSkeleton
			&& (!SequenceSkeleton->IsCompatibleForEditor(MeshSkeleton)
				|| !SequenceSkeleton->IsCompatibleMesh(SkeletalMesh->GetSkeletalMeshAsset(), /*bDoParentChainCheck*/ false))))
	{
		Result->SetError(TEXT("BakeToAnimSequence: the anim sequence's skeleton is not compatible with the bound mesh's"));
		return Result;
	}

	UAnimSeqExportOption* Options = ExportOptions;
	if (!Options)
	{
		Options = NewObject<UAnimSeqExportOption>(GetTransientPackage(), NAME_None);
		Options->CustomDisplayRate = Sequencer->GetFocusedDisplayRate();
	}

	{
		FScopedTransaction Transaction(LOCTEXT("BakeToAnimSequence", "Bake Mixer to Animation Sequence"));
		AnimSequence->Modify();
		if (!UE::Sequencer::AnimMixerBake::ExportMixerToAnimSequence(Sequencer, AnimSequence, Options, SkeletalMesh, Track,
			UE::Sequencer::AnimMixerBake::MakeLayerBakeFilter(FirstLayer, LastLayer)))
		{
			Transaction.Cancel();
			Result->SetError(TEXT("BakeToAnimSequence: the mixer evaluated no pose over the bake range"));
			return Result;
		}
	}
	UE::MovieSceneAnimMixerScripting::CompleteAfterEditorTick(Result);
	return Result;
}

UMovieSceneAnimMixerBakedTrackAsyncResult* UMovieSceneAnimMixerBakeExtensions::BakeToControlRigAsync(
	UMovieSceneAnimationMixerTrack* Track,
	UObject* ControlRig,
	int32 FirstLayer,
	int32 LastLayer)
{
	using namespace UE::MovieSceneAnimMixerScripting::Private;
	UMovieSceneAnimMixerBakedTrackAsyncResult* Result = NewObject<UMovieSceneAnimMixerBakedTrackAsyncResult>();
	FString Error;
	if (!IsTrackAccessible(Track, true, Error) || !CheckLayerRange(Track, FirstLayer, LastLayer, TEXT("BakeToControlRig"), Error))
	{
		Result->SetError(Error);
		return Result;
	}
	const UClass* NativeRigClass = Cast<UClass>(ControlRig);
	if (!IsValid(ControlRig) || (!ControlRig->IsAsset() && !(NativeRigClass && NativeRigClass->HasAnyClassFlags(CLASS_Native))))
	{
		Result->SetError(TEXT("BakeToControlRig: the Control Rig must be a valid asset or native class"));
		return Result;
	}
	if (NativeRigClass && NativeRigClass->HasAnyClassFlags(CLASS_Native))
	{
		if (!IsClassVisible(NativeRigClass))
		{
			Result->SetError(TEXT("BakeToControlRig: the Control Rig class is not visible in this editor"));
			return Result;
		}
	}
	else
	{
		const FAssetData ControlRigData(ControlRig);
		if (!IAssetTools::Get().IsAssetVisible(ControlRigData))
		{
			Result->SetError(TEXT("BakeToControlRig: the Control Rig asset is not visible in this editor"));
			return Result;
		}
		FText ReferenceFailure;
		if (!AssetScriptingUtils::PassesAssetReferenceFilter(Track->GetTypedOuter<UMovieSceneSequence>(), ControlRigData, &ReferenceFailure))
		{
			Result->SetError(FString::Printf(TEXT("BakeToControlRig: the Control Rig cannot be referenced by this sequence: %s"), *ReferenceFailure.ToString()));
			return Result;
		}
	}

	const TSharedPtr<ISequencer> Sequencer = GetBakeSequencer(Track, TEXT("BakeToControlRig"), Error);
	if (!Sequencer)
	{
		Result->SetError(Error);
		return Result;
	}

	UMovieSceneTrack* BakedTrack = nullptr;
	{
		FScopedTransaction Transaction(LOCTEXT("BakeToControlRig", "Bake Mixer to Control Rig"));
		FText BakeError;
		BakedTrack = UE::Sequencer::AnimMixerBake::BakeToControlRig(Sequencer, Track, FirstLayer, LastLayer, ControlRig, &BakeError);
		if (!BakedTrack)
		{
			Transaction.Cancel();
			Result->SetError(FString::Printf(TEXT("BakeToControlRig: %s"), *BakeError.ToString()));
			return Result;
		}
	}

	UE::MovieSceneAnimMixerScripting::CompleteAfterEditorTick(Result, [Result, WeakTrack = TWeakObjectPtr<UMovieSceneTrack>(BakedTrack)]()
	{
		if (UMovieSceneTrack* LiveTrack = WeakTrack.Get())
		{
			Result->SetValue(LiveTrack);
		}
		else
		{
			Result->SetError(TEXT("BakeToControlRig: the baked track was removed before the editor refreshed"));
		}
	});
	return Result;
}

#undef LOCTEXT_NAMESPACE
