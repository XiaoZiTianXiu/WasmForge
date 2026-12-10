// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/DecorationModelStorageExtension.h"

#include "MVVM/ViewModels/DecorationOutlinerModel.h"
#include "MVVM/ViewModels/SectionOutlinerModel.h"
#include "MVVM/ViewModels/ViewModelHierarchy.h"
#include "Decorations/IMovieSceneChannelDecoration.h"
#include "Decorations/IMovieSceneSectionProviderDecoration.h"
#include "Decorations/MovieSceneDecorationContainer.h"
#include "ISequencer.h"
#include "ISequencerDecorationEditor.h"

namespace UE::Sequencer
{

FDecorationModelStorageExtension::FDecorationModelStorageExtension()
{
}

void FDecorationModelStorageExtension::OnReinitialize()
{
	for (auto It = DecorationToModel.CreateIterator(); It; ++It)
	{
		if (It.Key().ResolveObjectPtr() == nullptr || It.Value().Pin().Get() == nullptr)
		{
			It.RemoveCurrent();
		}
	}
	DecorationToModel.Compact();
}

TSharedPtr<FDecorationOutlinerModel> FDecorationModelStorageExtension::FindOrCreateModel(
	UObject* Decoration,
	UMovieSceneDecorationContainerObject* Container,
	UMovieSceneTrack* ParentTrack,
	bool& bOutNewlyCreated)
{
	bOutNewlyCreated = false;

	if (!Decoration || !Container || !ParentTrack)
	{
		return nullptr;
	}

	FObjectKey DecorationKey(Decoration);
	if (TSharedPtr<FDecorationOutlinerModel> Existing = DecorationToModel.FindRef(DecorationKey).Pin())
	{
		return Existing;
	}

	TSharedPtr<FDecorationOutlinerModel> NewModel = MakeShared<FDecorationOutlinerModel>(ParentTrack, Container, Decoration);
	DecorationToModel.Add(DecorationKey, NewModel);
	bOutNewlyCreated = true;
	return NewModel;
}

TSharedPtr<FDecorationOutlinerModel> FDecorationModelStorageExtension::FindModel(
	const UObject* Decoration) const
{
	FObjectKey DecorationKey(Decoration);
	return DecorationToModel.FindRef(DecorationKey).Pin();
}

void FDecorationModelStorageExtension::SyncDecorationModels(
	UMovieSceneDecorationContainerObject* Container,
	UMovieSceneTrack* ParentTrack,
	FViewModelChildren& OutlinerChildren,
	ISequencer* InSequencer)
{
	if (!Container || !ParentTrack)
	{
		return;
	}

	// Build the set of currently visible decorations on this container
	TSet<UObject*> VisibleDecorations;
	VisibleDecorations.Reserve(Container->GetDecorationEntries().Num());
	Container->ForEachObjectDecoration([&VisibleDecorations, InSequencer](UObject* Decoration)
		{
			const bool bHasDecorationEditor = InSequencer
				&& InSequencer->FindDecorationEditor(Decoration->GetClass()) != nullptr;

			if (Cast<IMovieSceneChannelDecoration>(Decoration) ||
				Cast<IMovieSceneSectionProviderDecoration>(Decoration) ||
				bHasDecorationEditor)
			{
				VisibleDecorations.Add(Decoration);
			}
		});

	// Create or update models for each visible decoration
	for (UObject* Decoration : VisibleDecorations)
	{
		bool bNewlyCreated = false;
		TSharedPtr<FDecorationOutlinerModel> Model = FindOrCreateModel(Decoration, Container, ParentTrack, bNewlyCreated);
		if (Model)
		{
			OutlinerChildren.AddChild(Model);
			// New models get OnConstruct via the framework (SetSharedData). For existing models,
			// only reconstruct if the decoration's state actually changed.
			if (!bNewlyCreated && Model->NeedsReconstruct())
			{
				Model->OnConstruct();
			}
		}
	}

	// Collect stale decoration models before removing (can't modify list during iteration)
	TArray<TSharedPtr<FDecorationOutlinerModel>> StaleModels;
	for (TSharedPtr<FDecorationOutlinerModel> DecorationModel : OutlinerChildren.IterateSubList<FDecorationOutlinerModel>())
	{
		if (!DecorationModel)
		{
			continue;
		}

		// Only remove models that belong to this container
		if (DecorationModel->GetDecorationContainer().Get() != Container)
		{
			continue;
		}

		UObject* Decoration = DecorationModel->GetDecoration();
		if (!Decoration || !VisibleDecorations.Contains(Decoration))
		{
			StaleModels.Add(DecorationModel);
		}
	}

	for (const TSharedPtr<FDecorationOutlinerModel>& StaleModel : StaleModels)
	{
		StaleModel->RemoveFromParent();
	}

	// Clean up stale decoration models on section outliners. Undo reverts Decorations through
	// Serialize without firing a removal event, so those models outlive their decoration.
	for (TSharedPtr<FSectionOutlinerModel> SectionOutliner : OutlinerChildren.IterateSubList<FSectionOutlinerModel>())
	{
		if (!SectionOutliner)
		{
			continue;
		}

		UMovieSceneSection* Section = SectionOutliner->GetSection();
		if (!Section)
		{
			continue;
		}

		// Collect stale models from section outliner children
		StaleModels.Reset();
		FViewModelChildren SectionOutlinerChildren = SectionOutliner->GetChildList(EViewModelListType::Outliner);
		for (TSharedPtr<FDecorationOutlinerModel> DecorationModel : SectionOutlinerChildren.IterateSubList<FDecorationOutlinerModel>())
		{
			if (!DecorationModel)
			{
				continue;
			}

			UObject* Decoration = DecorationModel->GetDecoration();
			if (!Decoration)
			{
				StaleModels.Add(DecorationModel);
				continue;
			}

			// Check if this decoration is still on the section
			bool bStillExists = false;
			Section->ForEachObjectDecorationBreakable([Decoration, &bStillExists](UObject* const SectionDecoration)
				{
					if (SectionDecoration == Decoration)
					{
						bStillExists = true;
						return false;
					}
					return true;
				});

			if (!bStillExists)
			{
				StaleModels.Add(DecorationModel);
			}
		}

		for (const TSharedPtr<FDecorationOutlinerModel>& StaleModel : StaleModels)
		{
			StaleModel->RemoveFromParent();
		}
	}
}

} // namespace UE::Sequencer
