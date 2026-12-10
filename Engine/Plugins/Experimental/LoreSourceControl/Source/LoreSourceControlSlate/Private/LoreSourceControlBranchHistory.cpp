// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlBranchHistory.h"
#include "Containers/Ticker.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/Reply.h"
#include "Layout/Visibility.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/SNullWidget.h"
#include "SLoreRestoreAsLatest.h"


class FLoreSourceControlBranchHistoryDummyController : public ILoreSourceControlBranchHistoryController
{
public:
	FLoreSourceControlBranchHistoryDummyController()
	{
		EndDate = FDateTime::Today();
		StartDate = FDateTime::MinValue();

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot1 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot1->Id = TEXT("1");
		Snapshot1->Sequence = 1;
		Snapshot1->Message = TEXT("Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua.");
		Snapshot1->CreatedBy.DisplayName = FString(TEXT("TechyPizza"));
		Snapshot1->CreatedBy.Id = TEXT("2dbd50c1-baf5-4a70-91dd-c5e56cf3d5b4");
		Snapshots.Add(Snapshot1);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot2 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot2->Id = TEXT("2");
		Snapshot2->Sequence = 2;
		Snapshot2->Message = TEXT("Ut enim ad minim veniam, quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat.");
		Snapshot2->CreatedBy.DisplayName = FString(TEXT("BlackKnightlead"));
		Snapshot2->CreatedBy.Id = TEXT("b22c1d43-78c1-4e17-addd-6ef8695715bc");
		Snapshots.Add(Snapshot2);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot3 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot3->Id = TEXT("3");
		Snapshot3->Sequence = 3;
		Snapshot3->Message = TEXT("Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat nulla pariatur.");
		Snapshot3->bIsSkipped = true;
		Snapshot3->CreatedBy.DisplayName = FString(TEXT("KenAdams"));
		Snapshot3->CreatedBy.Id = TEXT("b22d1d43-77c1-4e17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot3);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot4 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot4->Id = TEXT("4");
		Snapshot4->Sequence = 4;
		Snapshot4->Message = TEXT("Excepteur sint occaecat cupidatat non proident, sunt in culpa qui officia deserunt mollit anim id est laborum.");
		Snapshot4->bIsSkipped = true;
		Snapshot4->CreatedBy.DisplayName = FString(TEXT("MarcusAurelius"));
		Snapshot4->CreatedBy.Id = TEXT("f32d1d43-77c1-4e17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot4);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot5 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot5->Id = TEXT("5");
		Snapshot5->Sequence = 5;
		Snapshot5->Message = TEXT("Sed ut perspiciatis unde omnis iste natus error sit voluptatem accusantium doloremque laudantium, totam rem aperiam, eaque ipsa quae ab illo inventore veritatis et quasi architecto beatae vitae dicta sunt explicabo.");
		Snapshot5->CreatedBy.DisplayName = FString(TEXT("ReginaPhalange"));
		Snapshot5->CreatedBy.Id = TEXT("f32d1d43-77c1-4f17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot5);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot6 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot6->Id = TEXT("6");
		Snapshot6->Sequence = 6;
		Snapshot6->Message = TEXT("Nemo enim ipsam voluptatem quia voluptas sit aspernatur aut odit aut fugit, sed quia consequuntur magni dolores eos qui ratione voluptatem sequi nesciunt.");
		Snapshot6->CreatedBy.DisplayName = FString(TEXT("ReginaPhalange"));
		Snapshot6->CreatedBy.Id = TEXT("f32d1d43-77c1-4f17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot6);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot7 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot7->Id = TEXT("7");
		Snapshot7->Sequence = 7;
		Snapshot7->Message = TEXT("Neque porro quisquam est, qui dolorem ipsum quia dolor sit amet");
		Snapshot7->CreatedBy.DisplayName = FString(TEXT("ReginaPhalange"));
		Snapshot7->CreatedBy.Id = TEXT("f32d1d43-77c1-4f17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot7);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot8 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot8->Id = TEXT("8");
		Snapshot8->Sequence = 8;
		Snapshot8->Message = TEXT("Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua.");
		Snapshot8->bIsSkipped = true;
		Snapshot8->CreatedBy.DisplayName = FString(TEXT("TechyPizza"));
		Snapshot8->CreatedBy.Id = TEXT("2dbd50c1-baf5-4a70-91dd-c5e56cf3d5b4");
		Snapshots.Add(Snapshot8);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot9 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot9->Id = TEXT("9");
		Snapshot9->Sequence = 9;
		Snapshot9->Message = TEXT("Ut enim ad minim veniam, quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat.");
		Snapshot9->bIsSkipped = true;
		Snapshot9->CreatedBy.DisplayName = FString(TEXT("BlackKnightlead"));
		Snapshot9->CreatedBy.Id = TEXT("b22c1d43-78c1-4e17-addd-6ef8695715bc");
		Snapshots.Add(Snapshot9);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot10 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot10->Id = TEXT("10");
		Snapshot10->Sequence = 10;
		Snapshot10->Message = TEXT("Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat nulla pariatur.");
		Snapshot10->bIsSkipped = true;
		Snapshot10->CreatedBy.DisplayName = FString(TEXT("KenAdams"));
		Snapshot10->CreatedBy.Id = TEXT("b22d1d43-77c1-4e17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot10);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot11 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot11->Id = TEXT("11");
		Snapshot11->Sequence = 11;
		Snapshot11->Message = TEXT("Excepteur sint occaecat cupidatat non proident, sunt in culpa qui officia deserunt mollit anim id est laborum.");
		Snapshot11->bIsSkipped = true;
		Snapshot11->CreatedBy.DisplayName = FString(TEXT("MarcusAurelius"));
		Snapshot11->CreatedBy.Id = TEXT("f32d1d43-77c1-4e17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot11);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot12 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot12->Id = TEXT("12");
		Snapshot12->Sequence = 12;
		Snapshot12->Message = TEXT("Sed ut perspiciatis unde omnis iste natus error sit voluptatem accusantium doloremque laudantium, totam rem aperiam, eaque ipsa quae ab illo inventore veritatis et quasi architecto beatae vitae dicta sunt explicabo.");
		Snapshot12->CreatedBy.DisplayName = FString(TEXT("ReginaPhalange"));
		Snapshot12->CreatedBy.Id = TEXT("f32d1d43-77c1-4f17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot12);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot13 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot13->Id = TEXT("13");
		Snapshot13->Sequence = 13;
		Snapshot13->Message = TEXT("Nemo enim ipsam voluptatem quia voluptas sit aspernatur aut odit aut fugit, sed quia consequuntur magni dolores eos qui ratione voluptatem sequi nesciunt.");
		Snapshot13->CreatedBy.DisplayName = FString(TEXT("ReginaPhalange"));
		Snapshot13->CreatedBy.Id = TEXT("f32d1d43-77c1-4f17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot13);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot14 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot14->Id = TEXT("14");
		Snapshot14->Sequence = 14;
		Snapshot14->Message = TEXT("Neque porro quisquam est, qui dolorem ipsum quia dolor sit amet");
		Snapshot14->CreatedBy.DisplayName = FString(TEXT("ReginaPhalange"));
		Snapshot14->CreatedBy.Id = TEXT("f32d1d43-77c1-4f17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot14);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot15 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot15->Id = TEXT("15");
		Snapshot15->Sequence = 15;
		Snapshot15->Message = TEXT("Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua.");
		Snapshot15->CreatedBy.DisplayName = FString(TEXT("TechyPizza"));
		Snapshot15->CreatedBy.Id = TEXT("2dbd50c1-baf5-4a70-91dd-c5e56cf3d5b4");
		Snapshots.Add(Snapshot15);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot16 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot16->Id = TEXT("16");
		Snapshot16->Sequence = 16;
		Snapshot16->Message = TEXT("Ut enim ad minim veniam, quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat.");
		Snapshot16->CreatedBy.DisplayName = FString(TEXT("BlackKnightlead"));
		Snapshot16->CreatedBy.Id = TEXT("b22c1d43-78c1-4e17-addd-6ef8695715bc");
		Snapshots.Add(Snapshot16);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot17 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot17->Id = TEXT("17");
		Snapshot17->Sequence = 17;
		Snapshot17->Message = TEXT("Sed ut perspiciatis unde omnis iste natus error sit voluptatem accusantium doloremque laudantium, totam rem aperiam, eaque ipsa quae ab illo inventore veritatis et quasi architecto beatae vitae dicta sunt explicabo.");
		Snapshot17->CreatedBy.DisplayName = FString(TEXT("ReginaPhalange"));
		Snapshot17->CreatedBy.Id = TEXT("f32d1d43-77c1-4f17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot17);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot18 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot18->Id = TEXT("18");
		Snapshot18->Sequence = 18;
		Snapshot18->Message = TEXT("Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat nulla pariatur.");
		Snapshot18->bIsSkipped = true;
		Snapshot18->CreatedBy.DisplayName = FString(TEXT("KenAdams"));
		Snapshot18->CreatedBy.Id = TEXT("b22d1d43-77c1-4e17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot18);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot19 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot19->Id = TEXT("19");
		Snapshot19->Sequence = 19;
		Snapshot19->Message = TEXT("Nemo enim ipsam voluptatem quia voluptas sit aspernatur aut odit aut fugit, sed quia consequuntur magni dolores eos qui ratione voluptatem sequi nesciunt.");
		Snapshot19->CreatedBy.DisplayName = FString(TEXT("ReginaPhalange"));
		Snapshot19->CreatedBy.Id = TEXT("f32d1d43-77c1-4f17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot19);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot20 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot20->Id = TEXT("20");
		Snapshot20->Sequence = 20;
		Snapshot20->Message = TEXT("Excepteur sint occaecat cupidatat non proident, sunt in culpa qui officia deserunt mollit anim id est laborum.");
		Snapshot20->bIsSkipped = true;
		Snapshot20->CreatedBy.DisplayName = FString(TEXT("MarcusAurelius"));
		Snapshot20->CreatedBy.Id = TEXT("f32d1d43-77c1-4e17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot20);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot21 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot21->Id = TEXT("21");
		Snapshot21->Sequence = 21;
		Snapshot21->Message = TEXT("Neque porro quisquam est, qui dolorem ipsum quia dolor sit amet");
		Snapshot21->CreatedBy.DisplayName = FString(TEXT("ReginaPhalange"));
		Snapshot21->CreatedBy.Id = TEXT("f32d1d43-77c1-4f17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot21);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot22 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot22->Id = TEXT("22");
		Snapshot22->Sequence = 22;
		Snapshot22->Message = TEXT("Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua.");
		Snapshot22->bIsSkipped = true;
		Snapshot22->CreatedBy.DisplayName = FString(TEXT("TechyPizza"));
		Snapshot22->CreatedBy.Id = TEXT("2dbd50c1-baf5-4a70-91dd-c5e56cf3d5b4");
		Snapshots.Add(Snapshot22);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot23 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot23->Id = TEXT("23");
		Snapshot23->Sequence = 23;
		Snapshot23->Message = TEXT("Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat nulla pariatur.");
		Snapshot23->bIsSkipped = true;
		Snapshot23->CreatedBy.DisplayName = FString(TEXT("KenAdams"));
		Snapshot23->CreatedBy.Id = TEXT("b22d1d43-77c1-4e17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot23);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot24 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot24->Id = TEXT("24");
		Snapshot24->Sequence = 24;
		Snapshot24->Message = TEXT("Ut enim ad minim veniam, quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat.");
		Snapshot24->bIsSkipped = true;
		Snapshot24->CreatedBy.DisplayName = FString(TEXT("BlackKnightlead"));
		Snapshot24->CreatedBy.Id = TEXT("b22c1d43-78c1-4e17-addd-6ef8695715bc");
		Snapshots.Add(Snapshot24);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot25 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot25->Id = TEXT("25");
		Snapshot25->Sequence = 25;
		Snapshot25->Message = TEXT("Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua.");
		Snapshot25->CreatedBy.DisplayName = FString(TEXT("TechyPizza"));
		Snapshot25->CreatedBy.Id = TEXT("2dbd50c1-baf5-4a70-91dd-c5e56cf3d5b4");
		Snapshots.Add(Snapshot25);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot26 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot26->Id = TEXT("26");
		Snapshot26->Sequence = 26;
		Snapshot26->Message = TEXT("Ut enim ad minim veniam, quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat.");
		Snapshot26->CreatedBy.DisplayName = FString(TEXT("BlackKnightlead"));
		Snapshot26->CreatedBy.Id = TEXT("b22c1d43-78c1-4e17-addd-6ef8695715bc");
		Snapshots.Add(Snapshot26);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot27 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot27->Id = TEXT("27");
		Snapshot27->Sequence = 27;
		Snapshot27->Message = TEXT("Sed ut perspiciatis unde omnis iste natus error sit voluptatem accusantium doloremque laudantium, totam rem aperiam, eaque ipsa quae ab illo inventore veritatis et quasi architecto beatae vitae dicta sunt explicabo.");
		Snapshot27->CreatedBy.DisplayName = FString(TEXT("ReginaPhalange"));
		Snapshot27->CreatedBy.Id = TEXT("f32d1d43-77c1-4f17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot27);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot28 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot28->Id = TEXT("28");
		Snapshot28->Sequence = 28;
		Snapshot28->Message = TEXT("Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat nulla pariatur.");
		Snapshot28->bIsSkipped = true;
		Snapshot28->CreatedBy.DisplayName = FString(TEXT("KenAdams"));
		Snapshot28->CreatedBy.Id = TEXT("b22d1d43-77c1-4e17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot28);

		TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot29 = MakeShared<FLoreSourceControlBranchHistoryData>();
		Snapshot29->Id = TEXT("29");
		Snapshot29->Sequence = 29;
		Snapshot29->Message = TEXT("Nemo enim ipsam voluptatem quia voluptas sit aspernatur aut odit aut fugit, sed quia consequuntur magni dolores eos qui ratione voluptatem sequi nesciunt.");
		Snapshot29->CreatedBy.DisplayName = FString(TEXT("ReginaPhalange"));
		Snapshot29->CreatedBy.Id = TEXT("f32d1d43-77c1-4f17-addd-6ef8695715bd");
		Snapshots.Add(Snapshot29);

		for (TSharedPtr<FLoreSourceControlBranchHistoryData> Snapshot : Snapshots)
		{
			Snapshot->Size = FMath::RandRange(0, 1024 * 1024 * 1024);
			Snapshot->CreatedAt = FDateTime::UtcNow() - FTimespan::FromDays(30 - StaticCast<uint32>(Snapshot->Sequence));
		}

		Snapshots.Sort([](TSharedPtr<FLoreSourceControlBranchHistoryData> Left, TSharedPtr<FLoreSourceControlBranchHistoryData> Right)
			{
				return Left->Sequence > Right->Sequence;
			});

		LocalSnapshotId = TEXT("25");
		LatestSnapshotId = TEXT("29");
	}

public:

	virtual void Refresh() override
	{
		TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>> FilteredSnapshots;
		FilteredSnapshots = Snapshots.FilterByPredicate([this](TSharedPtr<FLoreSourceControlBranchHistoryData> Element)
			{
				return Element->CreatedAt >= StartDate && Element->CreatedAt <= EndDate;
			});

		OnSourceControlBranchHistoryChanged.Broadcast(FilteredSnapshots);
	}

	virtual FString GetLocalRepositoryRoot() const override
	{
		return FString();
	}

	virtual FString GetLocalBranchId() const override
	{
		return FString();
	}

	virtual FString GetLocalBranchName() const override
	{
		return FString();
	}

	virtual FString GetLocalBranchPoint() const override
	{
		return FString();
	}

	virtual FString GetInspectingRepositoryRoot() const override
	{
		return FString();
	}
	
	virtual FString GetInspectingBranchId() const override
	{
		return FString();
	}
	
	virtual FString GetInspectingBranchName() const override
	{
		return FString();
	}
	
	virtual FString GetInspectingBranchPoint() const override
	{
		return FString();
	}

	virtual TArray<FString> GetRepositoryRoots() const override
	{
		return TArray<FString>();
	}

	virtual TArray<FString> GetBranchNames() const override
	{
		return TArray<FString>();
	}

	virtual FString GetLocalSnapshotId() const override
	{
		return LocalSnapshotId;
	}

	virtual FString GetLatestSnapshotId() const override
	{
		return LatestSnapshotId;
	}

	virtual uint64 GetLocalSnapshotSequence(const FString& InRepositoryRoot) const override
	{
		if (const TSharedPtr<FLoreSourceControlBranchHistoryData>* Snapshot = Snapshots.FindByPredicate([this](const TSharedPtr<FLoreSourceControlBranchHistoryData> Item) { return Item->Id == LocalSnapshotId; }))
		{
			return (*Snapshot)->Sequence;
		}
		return 0;
	}

	virtual uint64 GetLatestSnapshotSequence() const override
	{
		if (const TSharedPtr<FLoreSourceControlBranchHistoryData>* Snapshot = Snapshots.FindByPredicate([this](const TSharedPtr<FLoreSourceControlBranchHistoryData> Item) { return Item->Id == LatestSnapshotId; }))
		{
			return (*Snapshot)->Sequence;
		}
		return 0;
	}
	
	virtual uint32 GetSelectedDateFilter() const override
	{
		return 0;
	}

	virtual FString GetBranchName(const FString& InBranch) override
	{
		return FString();
	}

	virtual FString GetParentBranchId(const FString& InBranch) override
	{
		return FString();
	}

	virtual FString GetBranchCreatorName(const FString& InBranch) override
	{
		return FString();
	}

	virtual FString GetBranchCreatorId(const FString& InBranch) override
	{
		return FString();
	}

	virtual FString GetBranchRemoteHead(const FString& InBranch) override
	{
		return FString();
	}

	virtual int32 GetNumConflictsRemaining() const override
	{
		return 0;
	}

	virtual bool IsRewound() override
	{
		return false;
	}

	virtual bool IsRepositoryRewound(const FString& InRepositoryRoot) const override
	{
		return false;
	}

	virtual bool IsRepositoryModified(const FString& InRepositoryRoot) const override
	{
		return false;
	}

	virtual bool IsBranchSnapshotsLoading() const override
	{
		return false;
	}

	virtual bool IsBoundarySnapshot(const FString& InRevision) override
	{
		TSharedPtr<FLoreSourceControlBranchHistoryData>* CurrentSnapshot = Snapshots.FindByPredicate([InRevision](TSharedPtr<FLoreSourceControlBranchHistoryData> Item)
			{
				return Item->Id == InRevision;
			});
		if (CurrentSnapshot == nullptr || (*CurrentSnapshot)->bIsSkipped)
		{
			return false;
		}

		uint64 Sequence = (*CurrentSnapshot)->Sequence;

		TSharedPtr<FLoreSourceControlBranchHistoryData>* PreviousSnapshot = Snapshots.FindByPredicate([Sequence](TSharedPtr<FLoreSourceControlBranchHistoryData> Item)
			{
				return Item->Sequence == Sequence - 1;
			});

		if (PreviousSnapshot != nullptr && (*PreviousSnapshot)->bIsSkipped)
		{
			return true;
		}

		TSharedPtr<FLoreSourceControlBranchHistoryData>* NextSnapshot = Snapshots.FindByPredicate([Sequence](TSharedPtr<FLoreSourceControlBranchHistoryData> Item)
			{
				return Item->Sequence == Sequence + 1;
			});

		if (NextSnapshot != nullptr && (*NextSnapshot)->bIsSkipped)
		{
			return true;
		}

		return false;
	}

	virtual void RequestAssetsForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) override
	{
		FScopeLock Lock(&AssetsMapLock);

		if (AssetsForSnapshot.Contains(InRevision))
		{
			OnSourceControlSnapshotAssetsListMapChanged.Broadcast(InRepositoryRoot, InRevision);
			return;
		}

		uint64 NumBytes = 0;

		AssetsForSnapshot.Add(InRevision, TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>());
		for (uint32 Index = 0; Index < 10; Index++)
		{
			TSharedPtr<FLoreSourceControlSnapshotAssetsData> Asset = MakeShared<FLoreSourceControlSnapshotAssetsData>();
			Asset->AbsoluteFilePath = FString(TEXT("C:")) / FString(TEXT("Path")) / FString(TEXT("To")) / FString::FromInt(Index) / GetRandomString(Index) + FString(TEXT(".ext"));
			Asset->RelativeFilePath = FString(TEXT("Path")) / FString(TEXT("To")) / FString::FromInt(Index) / GetRandomString(Index) + FString(TEXT(".ext"));
			Asset->AssetName = FPaths::GetBaseFilename(Asset->RelativeFilePath);
			Asset->AssetClass = GetRandomString(Index);
			Asset->State = (EAssetState)FMath::RandRange(1, 3);
			Asset->Size = FMath::RandRange(4 * 1024, 64 * 1024);
			AssetsForSnapshot.Find(InRevision)->Add(Asset);

			NumBytes += Asset->Size;
		}
		BytesForSnapshot.Add(InRevision, NumBytes);

		OnSourceControlSnapshotAssetsListMapChanged.Broadcast(InRepositoryRoot, InRevision);
	}

	virtual void RequestDateFilterChange(uint32 InDateFilter) override
	{
		check(InDateFilter == 0);
	}

	virtual const TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>& GetAssetsForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) override
	{
		if (ensure(AssetsForSnapshot.Contains(InRevision)))
		{
			return *AssetsForSnapshot.Find(InRevision);
		}
		else
		{
			// GetAssetsForSnapshot() called before RequestAssetsForSnapshot()
			static TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>> Dummy;
			return Dummy;
		}
	}

	virtual uint32 GetNumAssetsForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) override
	{
		if (AssetsForSnapshot.Contains(InRevision))
		{
			return GetAssetsForSnapshot(InRepositoryRoot, InRevision).Num();
		}
		return 0;
	}

	virtual uint64 GetNumBytesForSnapshot(const FString& InRepositoryRoot, const FString& InRevision) override
	{
		if (uint64* NumBytes = BytesForSnapshot.Find(InRevision))
		{
			return *NumBytes;
		}
		return 0;
	}

	virtual uint32 GetNumDateFilters() override
	{
		return 1;
	}

	virtual FString GetAssetType(const FString& InAssetClass) override
	{
		if (AssetTypesForAssetClasses.Contains(InAssetClass))
		{
			return *AssetTypesForAssetClasses.Find(InAssetClass);
		}

		TArray<FString> AssetTypes = { TEXT("Texture"), TEXT("Material"), TEXT("StaticMesh"), TEXT("SkeletalMesh"), TEXT("SlateBrush"), TEXT("Actor") };
		AssetTypesForAssetClasses.Add(InAssetClass, AssetTypes[FMath::RandRange(0, AssetTypes.Num() - 1)]);
		return *AssetTypesForAssetClasses.Find(InAssetClass);
	}

	virtual FText GetDateFilterText(uint32 InDateFilter) override
	{
		return FText::FromString(TEXT("No date filter"));
	}

	virtual bool RequestNextRevisionsPage() override
	{
		return false;
	}

	virtual bool IsCheckInChangesAllowed() override
	{
		return true;
	}

	virtual bool IsSyncLatestAllowed() override
	{
		return true;
	}

	virtual bool IsRestoreAsLatestAllowed() override
	{
		return true;
	}

	virtual bool FocusViewport(const FString& File) override
	{
		return false;
	}

	virtual bool FocusContentBrowser(const FString& File) override
	{
		return false;
	}

	virtual bool FocusReferenceViewer(const FString& File) override
	{
		return false;
	}

	virtual bool FocusHistoryViewer(const FString& File) override
	{
		return false;
	}

	virtual bool IsFocusableInViewport(const FString& File) const override
	{
		return true;
	}

	virtual bool IsFocusableInContentBrowser(const FString& File) const override
	{
		return true;
	}

	virtual bool IsFocusableInReferenceViewer(const FString& File) const override
	{
		return true;
	}

	virtual bool IsFocusableInHistoryViewer(const FString& File) const override
	{
		return true;
	}

	virtual bool DiffAgainstPreviousRevision(const FString& File, const FString& RevisionId) override
	{
		return false;
	}

	virtual bool DiffAgainstWorkspace(const FString& File, const FString& RevisionId) override
	{
		return false;
	}

	virtual bool IsDiffableAgainstPreviousRevision(const FString& File, const FString& RevisionId) const override
	{
		return false;
	}

	virtual bool IsDiffableAgainstWorkspace(const FString& File, const FString& RevisionId) const override
	{
		return false;
	}

	virtual FReply CheckInChanges() override
	{
		return FReply::Handled();
	}

	virtual FReply SyncLatest() override
	{
		return FReply::Handled();
	}

	virtual FReply SyncTo(const FString& InRevision) override
	{
		LocalSnapshotId = InRevision;
		return FReply::Handled();
	}

	virtual FReply RestoreAsLatest(const FString& InRepositoryRoot) override
	{
		TSharedRef<SWindow> NewWindow = SNew(SWindow)
			.SizingRule(ESizingRule::Autosized)
			.SupportsMaximize(false)
			.SupportsMinimize(false);

		NewWindow->SetTitle(FText::FromString("Restore revision as Latest"));

		const uint64 LocalSnapshotSequence = GetLocalSnapshotSequence(InRepositoryRoot);
		TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>> FilteredSnapshots = Snapshots.FilterByPredicate([LocalSnapshotSequence](TSharedPtr<FLoreSourceControlBranchHistoryData> Element)
			{
				return Element->Sequence > LocalSnapshotSequence;
			});

		TSharedRef<SLoreRestoreAsLatestWidget> RestoreAsLatestWidget =
			SNew(SLoreRestoreAsLatestWidget)
			.ParentWindow(NewWindow)
			.Controller(LoreSourceControlBranchHistoryDummyController::Get())
			.Items(FilteredSnapshots)
			.RepositoryRoot(InRepositoryRoot);

		NewWindow->SetContent(
			RestoreAsLatestWidget
		);

		FSlateApplication::Get().AddModalWindow(NewWindow, NULL);

		return FReply::Handled();
	}

	virtual bool SwitchBranch(const FString& InBranchName) override
	{
		return false;
	}

	virtual bool CanSwitchBranch(const FString& InBranchName) const override
	{
		return false;
	}

public:
	virtual void InspectRepository(const FString& InRepositoryRoot) override
	{
		// No-op
	}

	virtual void InspectBranch(const FString& InBranchName) override
	{
		// No-op
	}

public:
	virtual FDelegateHandle RegisterSourceControlBranchHistoryChanged(const FLoreSourceControlBranchHistoryChanged::FDelegate& SourceControlBranchHistoryChanged) override
	{
		return OnSourceControlBranchHistoryChanged.Add(SourceControlBranchHistoryChanged);
	}

	virtual FDelegateHandle RegisterSourceControlSnapshotAssetsListMapChanged(const FLoreSourceControlSnapshotAssetsListMapChanged::FDelegate& SourceControlSnapshotAssetsListMapChanged) override
	{
		return OnSourceControlSnapshotAssetsListMapChanged.Add(SourceControlSnapshotAssetsListMapChanged);
	}

	virtual void UnregisterSourceControlBranchHistoryChanged(FDelegateHandle Handle) override
	{
		OnSourceControlBranchHistoryChanged.Remove(Handle);
	}

	virtual void UnregisterSourceControlSnapshotAssetsListMapChanged(FDelegateHandle Handle) override
	{
		OnSourceControlSnapshotAssetsListMapChanged.Remove(Handle);
	}

private:
	FString GetRandomString(int32 Length)
	{
		FString AllowedCharacters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz1234567890_";
		FString Output;

		for (int i = 0; i < Length; i++)
		{
			Output.AppendChar(AllowedCharacters[FMath::RandRange(0, AllowedCharacters.Len() - 1)]);
		}

		return Output;
	}

private:
	/** The list of dummy snapshots */
	TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>> Snapshots;

	/** A map associating a Snapshot to its list of affected assets */
	TMap<FString, TArray<TSharedPtr<FLoreSourceControlSnapshotAssetsData>>> AssetsForSnapshot;

	/** A map associating a Snapshot to its number of affected bytes */
	TMap<FString, uint64> BytesForSnapshot;

	/** A map associating the asset type to each asset class */
	TMap<FString, FString> AssetTypesForAssetClasses;

	/** For notifying when the branch history data is changed */
	FLoreSourceControlBranchHistoryChanged OnSourceControlBranchHistoryChanged;

	/** For notifying when the snapshot asset data is changed */
	FLoreSourceControlSnapshotAssetsListMapChanged OnSourceControlSnapshotAssetsListMapChanged;

	FCriticalSection AssetsMapLock;

	/** Initial date to use for filtering the snapshots list */
	FDateTime StartDate;

	/** Final date to use for filtering the snapshots list */
	FDateTime EndDate;

	/** The snapshot id of the currently synced snapshot */
	FString LocalSnapshotId;

	/** The snapshot id of the latest snapshot */
	FString LatestSnapshotId;
};

TSharedPtr<ILoreSourceControlBranchHistoryController> LoreSourceControlBranchHistoryDummyController::Get()
{
	static TSharedPtr<ILoreSourceControlBranchHistoryController> Controller = MakeShared<FLoreSourceControlBranchHistoryDummyController>();
	return Controller;
}
