// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Transcoder/TmvMediaTranscodeList.h"

#include "Algo/Sort.h"
#include "Algo/Unique.h"
#include "Misc/Paths.h"
#include "Transcoder/TmvMediaTranscodeMuxer.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TmvMediaTranscodeList)

FTmvMediaTranscodeListItem UTmvMediaTranscodeList::InvalidItem;

namespace UE::TmvMedia::Transcode
{
	const UScriptStruct* GetDefaultEncoderOptionsStruct()
	{
		// Preferred default encoder options is APV.
		const UScriptStruct* BaseStruct = FTmvMediaEncoderOptions::StaticStruct();

		const UScriptStruct* FoundStruct = nullptr;
		
		for (const UScriptStruct* CurrentStruct : TObjectRange<UScriptStruct>())
		{
			if (CurrentStruct != BaseStruct && CurrentStruct->IsChildOf(BaseStruct))
			{
				if (CurrentStruct->GetName().Contains(TEXT("apv")))
				{
					FoundStruct = CurrentStruct;
					break;
				}
				if (FoundStruct == nullptr)
				{
					FoundStruct = CurrentStruct;
				}
			}
		}

		return FoundStruct;
	}

	/** Whether two canvas sides are both set (non-zero) and differ. */
	static bool DoCanvasSidesDiffer(int32 InSideA, int32 InSideB)
	{
		return InSideA > 0 && InSideB > 0 && InSideA != InSideB;
	}
}

void UTmvMediaTranscodeList::InsertItemAt(int32 InItemIndex, const FTmvMediaTranscodeListItem* InItem)
{
	if (InItemIndex < 0)
	{
		return;
	}

	FTmvMediaTranscodeListItem NewItem;
	NewItem.Id = FGuid::NewGuid();

	if (InItem)
	{
		NewItem.Name = GenerateDuplicateName(InItem->Name);
		NewItem.Settings = InItem->Settings;
		NewItem.EncoderOptions = InItem->EncoderOptions;
	}
	else
	{
		NewItem.Name = GenerateNewItemName();
		NewItem.Settings.Muxer.Name = UTmvMediaTranscodeMuxer::GetDefaultMuxerFactoryName();
		if (const UScriptStruct* SelectedStruct = UE::TmvMedia::Transcode::GetDefaultEncoderOptionsStruct())
		{
			NewItem.EncoderOptions.InitializeAsScriptStruct(SelectedStruct);
		}
	}

	if (InItemIndex >= Items.Num())
	{
		Items.Add(MoveTemp(NewItem));
		OnItemEvent.Broadcast(this, FTmvMediaTranscodeListItemEventArgs{ETmvMediaTranscodeListItemEventType::ItemsAdded, {Items.Num()-1}});
	}
	else
	{
		Items.Insert(MoveTemp(NewItem), InItemIndex);
		OnItemEvent.Broadcast(this, FTmvMediaTranscodeListItemEventArgs{ETmvMediaTranscodeListItemEventType::ItemsAdded, {InItemIndex}});
	}
}
	
bool UTmvMediaTranscodeList::RemoveItemAt(int32 InItemIndex)
{
	if (Items.IsValidIndex(InItemIndex))
	{
		Items.RemoveAt(InItemIndex);
		OnItemEvent.Broadcast(this, FTmvMediaTranscodeListItemEventArgs{ETmvMediaTranscodeListItemEventType::ItemsRemoved, {InItemIndex}});
		return true;
	}
	return false;
}

void UTmvMediaTranscodeList::RemoveItems(TConstArrayView<int32> InItemIndices)
{
	// We need to remove the items starting from the highest index for the
	// removal to not change indices that are not yet removed.

	TArray<int32> SortedIndices;
	SortedIndices.Append(InItemIndices);
	Algo::Sort(SortedIndices);

	// Extra safety: Remove duplicate indices to prevent accidental extra deletions.
	SortedIndices.SetNum(Algo::Unique(SortedIndices));

	TArray<int32> RemovedIndices;
	RemovedIndices.Reserve(SortedIndices.Num());

	for (int32 Index : ReverseIterate(SortedIndices))
	{
		if (Items.IsValidIndex(Index))
		{
			Items.RemoveAt(Index);
			RemovedIndices.Add(Index);
		}
	}
	
	if (!RemovedIndices.IsEmpty())
	{
		FTmvMediaTranscodeListItemEventArgs ItemEventArgs;
		ItemEventArgs.Type = ETmvMediaTranscodeListItemEventType::ItemsRemoved;
		ItemEventArgs.ItemIndices = MoveTemp(RemovedIndices);
		OnItemEvent.Broadcast(this, ItemEventArgs);
	}
}

bool UTmvMediaTranscodeList::ValidateJobItem(const FTmvMediaTranscodeListItem& InJobItem, FString* OutError)
{
	auto AppendReason = [OutError](const TCHAR* InReason)
	{
		if (OutError)
		{
			if (!OutError->IsEmpty())
			{
				OutError->AppendChar(TEXT('\n'));
			}
			OutError->Append(InReason);
		}
	};

	bool bValid = true;
	if (!InJobItem.Settings.IsInputPathSet())
	{
		AppendReason(TEXT("Input path is not set."));
		bValid = false;
	}
	if (!InJobItem.Settings.IsOutputPathSet())
	{
		AppendReason(TEXT("Output path is not set."));
		bValid = false;
	}
	if (InJobItem.Settings.bMakeOutputAsset && InJobItem.Settings.OutputAssetDirectory.Path.IsEmpty())
	{
		AppendReason(TEXT("bMakeOutputAsset is set but OutputAssetDirectory is empty."));
		bValid = false;
	}
	const bool bNeedsMediaPlayer = InJobItem.Settings.bEnableTransform || InJobItem.Settings.bEnableTrim || InJobItem.Settings.bEnableOutputFrameRate
		|| InJobItem.Settings.bEnableOverlay;
	if (bNeedsMediaPlayer && !InJobItem.Settings.bUseMediaPlayer)
	{
		AppendReason(TEXT("Transform, trim, output frame rate and overlay need bUseMediaPlayer."));
		bValid = false;
	}
	if (InJobItem.Settings.bEnableOverlay)
	{
		const FTmvMediaTranscodeOverlay& Overlay = InJobItem.Settings.Overlay;
		if (!InJobItem.Settings.bEnableTransform)
		{
			AppendReason(TEXT("An overlay needs the transform: it sets the canvas the overlay is placed on."));
			bValid = false;
		}
		// A canvas side left at zero is only known when the picture is drawn, which checks the overlay against the frame then.
		else if (UE::TmvMedia::Transcode::DoCanvasSidesDiffer(Overlay.Transform.CanvasSize.X, InJobItem.Settings.Transform.CanvasSize.X)
			|| UE::TmvMedia::Transcode::DoCanvasSidesDiffer(Overlay.Transform.CanvasSize.Y, InJobItem.Settings.Transform.CanvasSize.Y))
		{
			AppendReason(TEXT("The overlay's canvas size must be the transform's."));
			bValid = false;
		}
		if (!FPaths::FileExists(InJobItem.Settings.GetAbsoluteOverlayPath()))
		{
			AppendReason(TEXT("The overlay file does not exist."));
			bValid = false;
		}
	}
	if (InJobItem.Settings.bEnableOutputFrameRate && (!InJobItem.Settings.OutputFrameRate.IsValid() || InJobItem.Settings.OutputFrameRate.Numerator <= 0))
	{
		AppendReason(TEXT("OutputFrameRate is not a valid frame rate."));
		bValid = false;
	}
	return bValid;
}

bool UTmvMediaTranscodeList::ReorderItems(int32 InFromIndex, int32 InToIndex)
{
	if (!Items.IsValidIndex(InFromIndex) || InToIndex < 0)
	{
		return false;
	}

	FTmvMediaTranscodeListItem ItemToMove = Items[InFromIndex];

	int32 MovedIndex;
	
	if (InToIndex >= Items.Num())
	{
		Items.Add(MoveTemp(ItemToMove));
		MovedIndex = Items.Num() - 1;
	}
	else
	{
		Items.Insert(MoveTemp(ItemToMove), InToIndex);
		MovedIndex = InToIndex;
	}
	
	if (MovedIndex > InFromIndex)
	{
		--MovedIndex;
		Items.RemoveAt(InFromIndex);
	}
	else
	{
		Items.RemoveAt(InFromIndex+1);
	}

	FTmvMediaTranscodeListItemEventArgs ItemEventArgs;
	ItemEventArgs.Type = ETmvMediaTranscodeListItemEventType::ItemsReordered;
	ItemEventArgs.ItemIndices.Add(MovedIndex);
	OnItemEvent.Broadcast(this, ItemEventArgs);
	return true;
}

void UTmvMediaTranscodeList::PostLoad()
{
	Super::PostLoad();
	
	for (FTmvMediaTranscodeListItem& Item : Items)
	{
		if (!Item.Id.IsValid())
		{
			Item.Id = FGuid::NewGuid();
		}
	}
}

#if WITH_EDITOR
void UTmvMediaTranscodeList::PostEditUndo()
{
	Super::PostEditUndo();

	// Trigger a ui refresh
	GetOnItemEvent().Broadcast(this, {ETmvMediaTranscodeListItemEventType::ItemsModified, {}});
}
#endif

FString UTmvMediaTranscodeList::GenerateNewItemName() const
{
	// Find the highest existing JobItem_N number to avoid collisions when items have been deleted.
	static const FString Prefix = TEXT("JobItem_");
	int32 MaxNumber = -1;
	for (const FTmvMediaTranscodeListItem& Item : Items)
	{
		if (Item.Name.StartsWith(Prefix))
		{
			int32 Number;
			if (LexTryParseString(Number, *Item.Name.RightChop(Prefix.Len())))
			{
				MaxNumber = FMath::Max(MaxNumber, Number);
			}
		}
	}
	return FString::Printf(TEXT("JobItem_%d"), MaxNumber + 1);
}

FString UTmvMediaTranscodeList::GenerateDuplicateName(const FString& InSourceName) const
{
	static const FString DupSuffix = TEXT("_Dup");

	// Strip any existing _Dup or _DupN suffix to get the base name.
	FString BaseName = InSourceName;
	if (BaseName.EndsWith(DupSuffix))
	{
		BaseName.LeftChopInline(DupSuffix.Len());
	}
	else
	{
		const int32 LastDupIdx = BaseName.Find(DupSuffix, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		if (LastDupIdx != INDEX_NONE)
		{
			const FString Tail = BaseName.RightChop(LastDupIdx + DupSuffix.Len());
			int32 Num;
			if (LexTryParseString(Num, *Tail))
			{
				BaseName.LeftInline(LastDupIdx);
			}
		}
	}

	// Find the highest existing dup index for this base name.
	// _Dup counts as index 1, _Dup2 as 2, etc.
	const FString DupPrefix = BaseName + DupSuffix;
	int32 MaxDupIndex = 0;
	for (const FTmvMediaTranscodeListItem& ExistingItem : Items)
	{
		if (ExistingItem.Name == DupPrefix)
		{
			MaxDupIndex = FMath::Max(MaxDupIndex, 1);
		}
		else if (ExistingItem.Name.StartsWith(DupPrefix))
		{
			const FString Tail = ExistingItem.Name.RightChop(DupPrefix.Len());
			int32 Num;
			if (LexTryParseString(Num, *Tail) && Num >= 2)
			{
				MaxDupIndex = FMath::Max(MaxDupIndex, Num);
			}
		}
	}

	return MaxDupIndex == 0
		? DupPrefix
		: FString::Printf(TEXT("%s_Dup%d"), *BaseName, MaxDupIndex + 1);
}


