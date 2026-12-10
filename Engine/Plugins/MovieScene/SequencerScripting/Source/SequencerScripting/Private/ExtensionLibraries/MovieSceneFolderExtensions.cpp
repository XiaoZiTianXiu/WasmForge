// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneFolderExtensions.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneFolder.h"
#include "MovieSceneSequence.h"
#include "MovieSceneTrack.h"
#include "MovieScene.h"
#include "SequencerScriptingAccess.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneFolderExtensions)

namespace
{
	// Returns true if Candidate is Folder or any folder below it. Folders already visited are skipped so a corrupt hierarchy terminates.
	bool IsFolderOrDescendant(const UMovieSceneFolder* Folder, const UMovieSceneFolder* Candidate, TSet<const UMovieSceneFolder*>& VisitedFolders)
	{
		if (Folder == Candidate)
		{
			return true;
		}

		bool bAlreadyVisited = false;
		VisitedFolders.Add(Folder, &bAlreadyVisited);
		if (bAlreadyVisited)
		{
			return false;
		}

		for (const UMovieSceneFolder* ChildFolder : Folder->GetChildFolders())
		{
			if (ChildFolder && IsFolderOrDescendant(ChildFolder, Candidate, VisitedFolders))
			{
				return true;
			}
		}
		return false;
	}

	bool IsFolderObjectAccessible(const UObject* Object, bool bRequireWritable, const TCHAR* NullMessage)
	{
		if (!Object)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(NullMessage);
			return false;
		}

		FString Error;
		if (!UE::SequencerScripting::IsObjectAccessibleForScripting(Object, bRequireWritable, Error))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(Error);
			return false;
		}
		return true;
	}

	bool IsFolderHierarchyAccessible(
		TArrayView<UMovieSceneFolder* const> Folders,
		bool bRequireWritable,
		TSet<const UMovieSceneFolder*>& ActiveFolders,
		TSet<const UMovieSceneFolder*>& CompletedFolders,
		TSet<const UMovieScene*>& CheckedMovieScenes)
	{
		for (UMovieSceneFolder* Folder : Folders)
		{
			if (Folder)
			{
				if (ActiveFolders.Contains(Folder))
				{
					UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot modify a folder hierarchy containing a cycle"));
					return false;
				}
				if (CompletedFolders.Contains(Folder))
				{
					continue;
				}
				// The access policy is decided by the owning asset and movie scene, which every folder of one scene shares.
				const UMovieScene* OwningMovieScene = Folder->GetTypedOuter<UMovieScene>();
				if (!OwningMovieScene || !CheckedMovieScenes.Contains(OwningMovieScene))
				{
					if (!IsFolderObjectAccessible(Folder, bRequireWritable, TEXT("Cannot access a null folder")))
					{
						return false;
					}
					if (OwningMovieScene)
					{
						CheckedMovieScenes.Add(OwningMovieScene);
					}
				}
				ActiveFolders.Add(Folder);
				if (!IsFolderHierarchyAccessible(Folder->GetChildFolders(), bRequireWritable, ActiveFolders, CompletedFolders, CheckedMovieScenes))
				{
					return false;
				}
				ActiveFolders.Remove(Folder);
				CompletedFolders.Add(Folder);
			}
		}
		return true;
	}

	bool IsFolderHierarchyAccessible(TArrayView<UMovieSceneFolder* const> Folders, bool bRequireWritable)
	{
		TSet<const UMovieSceneFolder*> ActiveFolders;
		TSet<const UMovieSceneFolder*> CompletedFolders;
		TSet<const UMovieScene*> CheckedMovieScenes;
		return IsFolderHierarchyAccessible(Folders, bRequireWritable, ActiveFolders, CompletedFolders, CheckedMovieScenes);
	}

	// A folder only references children owned by its own movie scene, so it never exposes content from another package.
	bool IsOwnedByFolderMovieScene(const UMovieSceneFolder* Folder, const UObject* Child, const TCHAR* ChildKind)
	{
		if (Child->GetTypedOuter<UMovieScene>() != Folder->GetTypedOuter<UMovieScene>())
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Cannot add a %s owned by a different movie scene"), ChildKind));
			return false;
		}
		return true;
	}

	bool AreFolderParentsWritable(UMovieSceneFolder* Folder)
	{
#if WITH_EDITORONLY_DATA
		// Adding a child removes it from every folder in the scene, and those removals call Modify even when absent.
		if (UMovieScene* MovieScene = Folder->GetTypedOuter<UMovieScene>())
		{
			return IsFolderHierarchyAccessible(MovieScene->GetRootFolders(), true);
		}
#endif
		return true;
	}
}

FName UMovieSceneFolderExtensions::GetFolderName(UMovieSceneFolder* Folder)
{
	if (!IsFolderObjectAccessible(Folder, false, TEXT("Cannot call GetFolderName on a null folder")))
	{
		return FName();
	}

	return Folder->GetFolderName();
}

bool UMovieSceneFolderExtensions::SetFolderName(UMovieSceneFolder* Folder, FName InFolderName)
{
	if (!IsFolderObjectAccessible(Folder, true, TEXT("Cannot call SetFolderName on a null folder")))
	{
		return false;
	}

	Folder->SetFolderName(InFolderName);
	return true;
}

FColor UMovieSceneFolderExtensions::GetFolderColor(UMovieSceneFolder* Folder)
{
	if (!IsFolderObjectAccessible(Folder, false, TEXT("Cannot call GetFolderColor on a null folder")))
	{
		return FColor();
	}

#if WITH_EDITORONLY_DATA
	return Folder->GetFolderColor();
#else
	return FColor();
#endif //WITH_EDITORONLY_DATA
}

bool UMovieSceneFolderExtensions::SetFolderColor(UMovieSceneFolder* Folder, FColor InFolderColor)
{
	if (!IsFolderObjectAccessible(Folder, true, TEXT("Cannot call SetFolderColor on a null folder")))
	{
		return false;
	}

#if WITH_EDITORONLY_DATA
	Folder->Modify();
	Folder->SetFolderColor(InFolderColor);
#endif //WITH_EDITORONLY_DATA
	return true;
}

int32 UMovieSceneFolderExtensions::GetSortingOrder(UMovieSceneFolder* const Folder)
{
	if (!IsFolderObjectAccessible(Folder, false, TEXT("Cannot call GetSortingOrder on a null folder")))
	{
		return -1;
	}

#if WITH_EDITORONLY_DATA
	return Folder->GetSortingOrder();
#else
	return -1;
#endif //WITH_EDITORONLY_DATA
}

void UMovieSceneFolderExtensions::SetSortingOrder(UMovieSceneFolder* const Folder, const int32 SortingOrder)
{
	if (!IsFolderObjectAccessible(Folder, true, TEXT("Cannot call SetSortingOrder on a null folder")))
	{
		return;
	}

#if WITH_EDITORONLY_DATA
	Folder->Modify();
	Folder->SetSortingOrder(SortingOrder);
#endif //WITH_EDITORONLY_DATA
}

TArray<UMovieSceneFolder*> UMovieSceneFolderExtensions::GetChildFolders(UMovieSceneFolder* Folder)
{
	if (!IsFolderObjectAccessible(Folder, false, TEXT("Cannot call GetChildFolders on a null folder")))
	{
		return TArray<UMovieSceneFolder*>();
	}

	TArray<UMovieSceneFolder*> Result(Folder->GetChildFolders());
	for (UMovieSceneFolder* ChildFolder : Result)
	{
		if (ChildFolder && !IsFolderObjectAccessible(ChildFolder, false, TEXT("Cannot access a null child folder")))
		{
			return {};
		}
	}
	return Result;
}

bool UMovieSceneFolderExtensions::AddChildFolder(UMovieSceneFolder* TargetFolder, UMovieSceneFolder* FolderToAdd)
{
	if (!IsFolderObjectAccessible(TargetFolder, true, TEXT("Cannot call AddChildFolder with a null parent folder")))
	{
		return false;
	}

	if (!IsFolderObjectAccessible(FolderToAdd, false, TEXT("Cannot call AddChildFolder with a null child folder")))
	{
		return false;
	}

	TSet<const UMovieSceneFolder*> VisitedFolders;
	if (IsFolderOrDescendant(FolderToAdd, TargetFolder, VisitedFolders))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot add a folder to itself or one of its descendants"));
		return false;
	}

	if (!IsOwnedByFolderMovieScene(TargetFolder, FolderToAdd, TEXT("folder"))
		|| !IsFolderHierarchyAccessible(MakeArrayView(&FolderToAdd, 1), false)
		|| !AreFolderParentsWritable(TargetFolder))
	{
		return false;
	}

	TargetFolder->AddChildFolder(FolderToAdd);
	return true;
}

bool UMovieSceneFolderExtensions::RemoveChildFolder(UMovieSceneFolder* TargetFolder, UMovieSceneFolder* FolderToRemove)
{
	if (!IsFolderObjectAccessible(TargetFolder, true, TEXT("Cannot call RemoveChildFolder with a null parent folder")))
	{
		return false;
	}

	if (!IsFolderObjectAccessible(FolderToRemove, false, TEXT("Cannot call RemoveChildFolder with a null child folder")))
	{
		return false;
	}
	
	TargetFolder->RemoveChildFolder(FolderToRemove);
	return true;
}

TArray<UMovieSceneTrack*> UMovieSceneFolderExtensions::GetChildTracks(UMovieSceneFolder* Folder)
{
	if (!IsFolderObjectAccessible(Folder, false, TEXT("Cannot call GetChildTracks with a null folder")))
	{
		return TArray<UMovieSceneTrack*>();
	}

	for (UMovieSceneTrack* ChildTrack : Folder->GetChildTracks())
	{
		if (ChildTrack && !IsFolderObjectAccessible(ChildTrack, false, TEXT("Cannot access a null child track")))
		{
			return {};
		}
	}
	return Folder->GetChildTracks();
}

bool UMovieSceneFolderExtensions::AddChildTrack(UMovieSceneFolder* Folder, UMovieSceneTrack* InTrack)
{
	if (!IsFolderObjectAccessible(Folder, true, TEXT("Cannot call AddChildTrack with a null folder")))
	{
		return false;
	}

	if (!IsFolderObjectAccessible(InTrack, false, TEXT("Cannot call AddChildTrack with a null track")))
	{
		return false;
	}

	if (!IsOwnedByFolderMovieScene(Folder, InTrack, TEXT("track")) || !AreFolderParentsWritable(Folder))
	{
		return false;
	}

	Folder->AddChildTrack(InTrack);
	return true;
}

bool UMovieSceneFolderExtensions::RemoveChildTrack(UMovieSceneFolder* Folder, UMovieSceneTrack* InTrack)
{
	if (!IsFolderObjectAccessible(Folder, true, TEXT("Cannot call RemoveChildTrack with a null folder")))
	{
		return false;
	}

	if (!IsFolderObjectAccessible(InTrack, false, TEXT("Cannot call RemoveChildTrack with a null track")))
	{
		return false;
	}

	Folder->RemoveChildTrack(InTrack);
	return true;
}

TArray<FMovieSceneBindingProxy> UMovieSceneFolderExtensions::GetChildObjectBindings(UMovieSceneFolder* Folder)
{
	if (!IsFolderObjectAccessible(Folder, false, TEXT("Cannot call GetChildObjectBindings with a null folder")))
	{
		return TArray<FMovieSceneBindingProxy>();
	}

	TArray<FMovieSceneBindingProxy> Result;

	// Attempt to get the sequence reference from the folder
	UMovieScene* MovieScene = Cast<UMovieScene>(Folder->GetOuter());
	if (!MovieScene)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot call GetChildObjectBindings on a folder without an owning movie scene"));
		return TArray<FMovieSceneBindingProxy>();
	}

	UMovieSceneSequence* Sequence = Cast<UMovieSceneSequence>(MovieScene->GetOuter());
	if (!Sequence)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot call GetChildObjectBindings on a movie scene without an owning sequence"));
		return TArray<FMovieSceneBindingProxy>();
	}

	for (FGuid ID : Folder->GetChildObjectBindings())
	{
		Result.Add(FMovieSceneBindingProxy(ID, Sequence));
	}

	return Result;
}

bool UMovieSceneFolderExtensions::AddChildObjectBinding(UMovieSceneFolder* Folder, FMovieSceneBindingProxy InObjectBinding)
{
	if (!IsFolderObjectAccessible(Folder, true, TEXT("Cannot call AddChildObjectBinding with a null folder")))
	{
		return false;
	}

	if (!InObjectBinding.BindingID.IsValid())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot call AddChildObjectBinding with an invalid binding GUID"));
		return false;
	}

	if (InObjectBinding.Sequence && !IsFolderObjectAccessible(InObjectBinding.Sequence, false, TEXT("Cannot access a null binding sequence")))
	{
		return false;
	}

	if (!AreFolderParentsWritable(Folder))
	{
		return false;
	}

	Folder->AddChildObjectBinding(InObjectBinding.BindingID);
	return true;
}

bool UMovieSceneFolderExtensions::RemoveChildObjectBinding(UMovieSceneFolder* Folder, const FMovieSceneBindingProxy InObjectBinding)
{
	if (!IsFolderObjectAccessible(Folder, true, TEXT("Cannot call RemoveChildObjectBinding with a null folder")))
	{
		return false;
	}

	if (!InObjectBinding.BindingID.IsValid())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot call RemoveChildObjectBinding with an invalid binding GUID"));
		return false;
	}

	if (InObjectBinding.Sequence && !IsFolderObjectAccessible(InObjectBinding.Sequence, false, TEXT("Cannot access a null binding sequence")))
	{
		return false;
	}

	Folder->RemoveChildObjectBinding(InObjectBinding.BindingID);
	return true;
}

