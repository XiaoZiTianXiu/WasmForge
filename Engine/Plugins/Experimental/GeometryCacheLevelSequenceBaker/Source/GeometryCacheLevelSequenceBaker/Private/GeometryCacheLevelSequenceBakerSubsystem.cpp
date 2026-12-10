// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCacheLevelSequenceBakerSubsystem.h"

#include "Editor.h"
#include "GeometryCache.h"
#include "GeometryCacheLevelSequenceBaker.h"
#include "IAssetTools.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/PackageName.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "SequencerScriptingAccess.h"
#include "ToolsetCore/ToolsetPermissionProvider.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GeometryCacheLevelSequenceBakerSubsystem)

UGeometryCacheBakeAsyncResult* UGeometryCacheLevelSequenceBakerSubsystem::BakeToGeometryCacheAsync(
	UMovieSceneSequence* Sequence,
	const FString& PackageName,
	const TArray<FMovieSceneBindingProxy>& Bindings,
	int32 NumSamplesPerFrame)
{
	UGeometryCacheBakeAsyncResult* Result = NewObject<UGeometryCacheBakeAsyncResult>();
	auto Fail = [Result](const FString& Error)
	{
		Result->SetError(FString::Printf(TEXT("BakeToGeometryCache: %s"), *Error));
		return Result;
	};

	if (!IsValid(Sequence) || !Sequence->GetMovieScene())
	{
		return Fail(TEXT("the sequence must be a valid sequence"));
	}

	// The non-raising check, since failures complete the result rather than raise. Reading is enough: the bake's
	// changes to the sequence's playback settings are restored when it ends.
	FString AccessError;
	if (!UE::SequencerScripting::IsObjectAccessibleForScripting(Sequence, false, AccessError))
	{
		return Fail(AccessError);
	}

	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	if (!Sequencer || Sequencer->GetFocusedMovieSceneSequence() != Sequence)
	{
		return Fail(TEXT("the sequence must be the one focused in Sequencer"));
	}

	if (!FPackageName::IsValidLongPackageName(PackageName))
	{
		return Fail(FString::Printf(TEXT("'%s' is not a valid package name; it must be a long package name under a mounted content root, such as /Game/GeometryCaches/MyCache"), *PackageName));
	}

	FString PathError;
	if (!FGeometryCacheLevelSequenceBaker::IsAssetPathFree(PackageName, PathError))
	{
		return Fail(PathError);
	}

	if (!IAssetTools::Get().AllPassWritableFolderFilter({ FPackageName::GetLongPackagePath(PackageName) }))
	{
		return Fail(FString::Printf(TEXT("'%s' is not in a folder this editor can write to"), *PackageName));
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	TArray<FGuid> CandidateBindings;
	if (Bindings.Num() == 0)
	{
		for (const FMovieSceneBinding& Binding : const_cast<const UMovieScene*>(MovieScene)->GetBindings())
		{
			CandidateBindings.Add(Binding.GetObjectGuid());
		}
	}
	else
	{
		for (const FMovieSceneBindingProxy& Binding : Bindings)
		{
			if (Binding.Sequence != Sequence || !MovieScene->FindBinding(Binding.BindingID))
			{
				return Fail(FString::Printf(TEXT("binding %s is not a binding of the sequence"), *Binding.BindingID.ToString()));
			}
			CandidateBindings.AddUnique(Binding.BindingID);
		}
	}

	FString Error;
	const bool bStarted = FGeometryCacheLevelSequenceBaker::StartBake(
		Sequencer.ToSharedRef(),
		FGeometryCacheLevelSequenceBaker::RemoveChildBindings(MovieScene, CandidateBindings),
		PackageName,
		NumSamplesPerFrame,
		[WeakResult = TWeakObjectPtr<UGeometryCacheBakeAsyncResult>(Result)](UGeometryCache* GeometryCache, const FString& BakeError)
		{
			UGeometryCacheBakeAsyncResult* PinnedResult = WeakResult.Get();
			if (!PinnedResult)
			{
				return;
			}

			if (GeometryCache)
			{
				PinnedResult->SetValue(GeometryCache);
			}
			else
			{
				PinnedResult->SetError(FString::Printf(TEXT("BakeToGeometryCache: %s"), *BakeError));
			}
		},
		[WeakResult = TWeakObjectPtr<UGeometryCacheBakeAsyncResult>(Result)]()
		{
			const UGeometryCacheBakeAsyncResult* PinnedResult = WeakResult.Get();
			return PinnedResult && PinnedResult->IsCanceled();
		},
		Error);

	if (!bStarted)
	{
		return Fail(Error);
	}

	return Result;
}

bool UGeometryCacheLevelSequenceBakerSubsystem::IsBaking() const
{
	return FGeometryCacheLevelSequenceBaker::IsBaking();
}

bool UGeometryCacheLevelSequenceBakerSubsystem::CancelBake()
{
	return FGeometryCacheLevelSequenceBaker::RequestCancel();
}

UObject* UGeometryCacheLevelSequenceBakerSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UGeometryCacheLevelSequenceBakerSubsystem>() : nullptr;
}

TArray<FName> UGeometryCacheLevelSequenceBakerSubsystem::GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	if (Provider && Provider->IsRestricted())
	{
		// The bake copies the geometry and materials of whatever meshes the sequence binds into a new asset the caller owns.
		return { GET_FUNCTION_NAME_CHECKED(UGeometryCacheLevelSequenceBakerSubsystem, BakeToGeometryCacheAsync) };
	}
	return {};
}
