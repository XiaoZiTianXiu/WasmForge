// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/Selection/SavedSelection.h"
#include "CurveEditor.h"
#include "CurveModel.h"
#include "IKeyArea.h"
#include "MVVM/Extensions/IOutlinerExtension.h"
#include "MVVM/SectionModelStorageExtension.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SectionModel.h"
#include "MVVM/ViewModels/ViewModelIterators.h"

namespace UE::Sequencer
{

// Saved selection expires after this many frames. The rebuild that follows an undo only takes a few.
constexpr uint64 MaxSavedSelectionFrames = 60;

FSavedSelection::FSavedEntry::FSavedEntry()
	: SaveFrameNumber(GFrameCounter)
{
}

bool FSavedSelection::FSavedEntry::IsExpired() const
{
	return GFrameCounter - SaveFrameNumber > MaxSavedSelectionFrames;
}

void FSavedSelection::SaveOrphaned(FSequencerSelection& OutSelection, const FViewModelPtr& InRootModel)
{
	SaveOrphanedTrackAreaKeys(OutSelection.KeySelection, InRootModel);
	SaveOrphanedOutlinerNodes(OutSelection.Outliner, InRootModel);
	SaveOrphanedTrackAreaItems(OutSelection.TrackArea, InRootModel);
}

void FSavedSelection::RestoreSaved(FSequencerSelection& OutSelection, const FViewModelPtr& InRootModel)
{
	RestoreSavedOutlinerNodes(OutSelection.Outliner, InRootModel);
	RestoreTrackAreaKeys(OutSelection.KeySelection, InRootModel);
	RestoreTrackAreaSections(OutSelection.TrackArea, InRootModel);
}

void FSavedSelection::ForgetSaved(const ESelectionTypeFlags InFlags, const bool bInIncludeCurveKeys)
{
	if (EnumHasAnyFlags(InFlags, ESelectionTypeFlags::Outliner))
	{
		SavedOutlinerPaths.Empty();
	}

	if (EnumHasAnyFlags(InFlags, ESelectionTypeFlags::TrackArea))
	{
		SavedSections.Empty();
	}

	if (EnumHasAnyFlags(InFlags, ESelectionTypeFlags::KeySelection))
	{
		SavedTrackAreaKeys.Empty();

		if (bInIncludeCurveKeys)
		{
			SavedCurveKeys.Empty();
		}
	}
}

void FSavedSelection::SaveOrphanedTrackAreaKeys(FKeySelection& OutKeySelection, const FViewModelPtr& InRootModel)
{
	OutKeySelection.RemoveByPredicate([this, &OutKeySelection, &InRootModel](const FKeyHandle InKey)
		{
			// A channel model detached from the tree can outlive the teardown through widget references,
			// so being alive is not enough. It has to still sit under the root to keep its keys.
			const TViewModelPtr<FChannelModel> Channel = OutKeySelection.GetModelForKey(InKey);
			if (Channel.IsValid() && Channel->GetSection() && InRootModel.IsValid() && Channel.AsModel()->GetRoot() == InRootModel)
			{
				return false;
			}

			// Only worth saving while the owning object is still around to be rebuilt against
			const FChannelOwnerIdentity* const Identity = OutKeySelection.FindChannelIdentity(InKey);
			if (Identity && Identity->WeakOwner.IsValid())
			{
				FSavedTrackAreaKey& Saved = SavedTrackAreaKeys.AddDefaulted_GetRef();
				Saved.Identity = *Identity;
				Saved.Key = InKey;
			}

			return true;
		});
}

void FSavedSelection::RestoreTrackAreaKeys(FKeySelection& OutKeySelection, const FViewModelPtr& InRootModel)
{
	if (SavedTrackAreaKeys.IsEmpty() || !InRootModel.IsValid())
	{
		return;
	}

	// The undo buffer keeps a deleted section alive, so unmatched keys expire like the curve keys do.
	// Expired first so a stale save cannot come back on a later hierarchy change.
	SavedTrackAreaKeys.RemoveAll([](const FSavedTrackAreaKey& InSaved)
		{
			return !InSaved.Identity.WeakOwner.IsValid() || InSaved.IsExpired();
		});

	for (const TViewModelPtr<FChannelModel>& Channel : InRootModel->GetDescendantsOfType<FChannelModel>())
	{
		if (SavedTrackAreaKeys.IsEmpty())
		{
			break;
		}

		const TSharedPtr<IKeyArea> KeyArea = Channel->GetKeyArea();
		if (!KeyArea.IsValid())
		{
			continue;
		}

		const FChannelOwnerIdentity ChannelIdentity = FChannelOwnerIdentity::FromChannel(*Channel);

		TArray<FKeyHandle> ChannelKeys;
		bool bChannelKeysGathered = false;

		for (int32 Index = SavedTrackAreaKeys.Num() - 1; Index >= 0; --Index)
		{
			const FSavedTrackAreaKey& Saved = SavedTrackAreaKeys[Index];
			if (Saved.Identity != ChannelIdentity)
			{
				continue;
			}

			// Skip handles the undo removed along with their keys
			if (!bChannelKeysGathered)
			{
				KeyArea->GetKeyHandles(ChannelKeys);
				bChannelKeysGathered = true;
			}

			if (ChannelKeys.Contains(Saved.Key))
			{
				OutKeySelection.Select(Channel, Saved.Key);
			}

			SavedTrackAreaKeys.RemoveAtSwap(Index);
		}
	}
}

void FSavedSelection::CacheTrackAreaSections(const FTrackAreaSelection& InTrackArea)
{
	for (const TViewModelPtr<FSectionModel>& SectionModel : InTrackArea.Filter<FSectionModel>())
	{
		if (!TrackAreaSections.Contains(SectionModel))
		{
			TrackAreaSections.Add(SectionModel, SectionModel->GetSection());
		}
	}

	for (auto It = TrackAreaSections.CreateIterator(); It; ++It)
	{
		if (!InTrackArea.IsSelected(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
}

void FSavedSelection::SaveOrphanedTrackAreaItems(FTrackAreaSelection& OutTrackArea, const FViewModelPtr& InRootModel)
{
	OutTrackArea.RemoveByPredicate([this, &InRootModel](const FWeakViewModelPtr& InWeakItem)
		{
			// Same rule as the keys. A model still alive but no longer under the root has been replaced.
			const FViewModelPtr Item = InWeakItem.Pin();
			if (Item.IsValid() && InRootModel.IsValid() && Item->GetRoot() == InRootModel)
			{
				return false;
			}

			// Only worth saving while the section is still around to be rebuilt against. A selection
			// torn down before its first broadcast has no cache entry, so an alive model hands its
			// section over directly.
			TWeakObjectPtr<UMovieSceneSection> Section;
			if (!TrackAreaSections.RemoveAndCopyValue(InWeakItem, Section) && Item.IsValid())
			{
				if (const FSectionModel* const SectionModel = Item->CastThis<FSectionModel>())
				{
					Section = SectionModel->GetSection();
				}
			}

			if (Section.IsValid())
			{
				FSavedSection& Saved = SavedSections.AddDefaulted_GetRef();
				Saved.Section = Section;
				return true;
			}

			// Non-section items (folders, layer bars) have no saved identity to come back through, and
			// their models are reused across rebuilds, so an alive one stays selected while detached
			return !Item.IsValid();
		});
}

void FSavedSelection::RestoreTrackAreaSections(FTrackAreaSelection& OutTrackArea, const FViewModelPtr& InRootModel)
{
	if (SavedSections.IsEmpty() || !InRootModel.IsValid())
	{
		return;
	}

	// A deleted section stays alive in the undo buffer, so unmatched sections expire like the keys do.
	// Expired first so a stale save cannot come back on a later hierarchy change.
	SavedSections.RemoveAll([](const FSavedSection& InSaved)
		{
			return !InSaved.Section.IsValid() || InSaved.IsExpired();
		});

	FSectionModelStorageExtension* const SectionStorage = InRootModel->CastThis<FSectionModelStorageExtension>();
	if (!SectionStorage)
	{
		return;
	}

	for (int32 Index = SavedSections.Num() - 1; Index >= 0; --Index)
	{
		// The storage map keeps a detached model reachable while widget references hold it alive, so
		// only a model still under the root comes back, matching the save side's rule
		const TSharedPtr<FSectionModel> SectionModel = SectionStorage->FindModelForSection(SavedSections[Index].Section.Get());
		if (SectionModel.IsValid() && SectionModel->GetRoot() == InRootModel)
		{
			OutTrackArea.Select(SectionModel);
			SavedSections.RemoveAtSwap(Index);
		}
	}
}

void FSavedSelection::SaveCurveKeys(const FChannelOwnerIdentity& InIdentity, const FKeyHandleSet& InKeys)
{
	if (InKeys.Num() == 0)
	{
		return;
	}

	FSavedCurveKeys& Saved = SavedCurveKeys.AddDefaulted_GetRef();
	Saved.Identity = InIdentity;
	Saved.Keys = InKeys;
}

void FSavedSelection::RestoreCurveKeys(FCurveEditor& InCurveEditor)
{
	// Expired first so a stale save cannot come back on a later tick
	SavedCurveKeys.RemoveAll([](const FSavedCurveKeys& InSaved)
		{
			return InSaved.IsExpired();
		});

	for (const TPair<FCurveModelID, TUniquePtr<FCurveModel>>& CurvePair : InCurveEditor.GetCurves())
	{
		if (SavedCurveKeys.IsEmpty())
		{
			break;
		}

		const FCurveModel* const Curve = CurvePair.Value.Get();
		const FChannelOwnerIdentity CurveIdentity = FChannelOwnerIdentity::FromCurve(*Curve);

		TArray<FKeyHandle> CurveKeys;
		bool bCurveKeysGathered = false;

		for (int32 Index = SavedCurveKeys.Num() - 1; Index >= 0; --Index)
		{
			FSavedCurveKeys& Saved = SavedCurveKeys[Index];
			if (Saved.Identity != CurveIdentity)
			{
				continue;
			}

			// Skip handles the undo removed along with their keys
			if (!bCurveKeysGathered)
			{
				CurveKeys = Curve->GetAllKeys();
				bCurveKeysGathered = true;
			}

			for (const FKeyHandle Handle : Saved.Keys.AsArray())
			{
				if (CurveKeys.Contains(Handle))
				{
					InCurveEditor.Selection.Add(CurvePair.Key, Saved.Keys.PointType(Handle), Handle);
				}
			}

			SavedCurveKeys.RemoveAtSwap(Index);
		}
	}
}

bool FSavedSelection::HasSavedCurveKeys() const
{
	return !SavedCurveKeys.IsEmpty();
}

void FSavedSelection::CacheOutlinerNodePaths(const FOutlinerSelection& InOutliner)
{
	for (const TViewModelPtr<IOutlinerExtension> OutlinerItem : InOutliner)
	{
		// Recomputed every pass so a rename or reparent while selected cannot leave a stale path
		OutlinerNodePaths.Add(OutlinerItem, { OutlinerItem->GetIdentifier(), IOutlinerExtension::GetPathName(OutlinerItem.AsModel()) });
	}

	for (auto It = OutlinerNodePaths.CreateIterator(); It; ++It)
	{
		if (!InOutliner.IsSelected(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
}

void FSavedSelection::SaveOrphanedOutlinerNodes(FOutlinerSelection& OutOutliner, const FViewModelPtr& InRootModel)
{
	OutOutliner.RemoveByPredicate([this, &InRootModel](const TWeakViewModelPtr<IOutlinerExtension>& InWeakNode)
		{
			// Same rule as the keys. A model still alive but no longer under the root has been replaced.
			const TViewModelPtr<IOutlinerExtension> Node = InWeakNode.Pin();
			if (Node.IsValid() && InRootModel.IsValid() && Node.AsModel()->GetRoot() == InRootModel)
			{
				return false;
			}

			FOutlinerNodePath NodePath;
			if (OutlinerNodePaths.RemoveAndCopyValue(InWeakNode, NodePath))
			{
				FSavedOutlinerPath& Saved = SavedOutlinerPaths.AddDefaulted_GetRef();
				Saved.NodePath = MoveTemp(NodePath);
			}

			return true;
		});
}

void FSavedSelection::RestoreSavedOutlinerNodes(FOutlinerSelection& OutOutliner, const FViewModelPtr& InRootModel)
{
	if (SavedOutlinerPaths.IsEmpty() || !InRootModel.IsValid())
	{
		return;
	}

	// The teardown that orphaned the nodes leaves the tree empty until the next update rebuilds it, so paths wait
	// for their node like the keys and sections do. Expired first so a stale save cannot come back on a later hierarchy change.
	SavedOutlinerPaths.RemoveAll([](const FSavedOutlinerPath& InSaved)
		{
			return InSaved.IsExpired();
		});

	for (const TViewModelPtr<IOutlinerExtension>& Node : InRootModel->GetDescendantsOfType<IOutlinerExtension>())
	{
		if (SavedOutlinerPaths.IsEmpty())
		{
			break;
		}

		// The leaf name rejects rows cheaply, so the path string only builds for rows that can match
		const FName NodeLeafName = Node->GetIdentifier();
		TOptional<FString> NodePath;
		const int32 Index = SavedOutlinerPaths.IndexOfByPredicate([&Node, &NodeLeafName, &NodePath](const FSavedOutlinerPath& InSaved)
			{
				if (InSaved.NodePath.LeafName != NodeLeafName)
				{
					return false;
				}

				if (!NodePath.IsSet())
				{
					NodePath = IOutlinerExtension::GetPathName(Node.AsModel());
				}

				return InSaved.NodePath.Path == NodePath.GetValue();
			});

		if (Index != INDEX_NONE)
		{
			OutOutliner.Select(Node);
			SavedOutlinerPaths.RemoveAtSwap(Index);
		}
	}
}

} // namespace UE::Sequencer
