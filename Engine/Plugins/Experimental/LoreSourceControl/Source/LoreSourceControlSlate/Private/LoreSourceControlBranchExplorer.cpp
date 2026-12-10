// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlBranchExplorer.h"
#include "LoreSourceControlBranchExplorerHooks.h"
#include "HAL/IConsoleManager.h"
#include "JsonObjectConverter.h"
#include "Policies/CondensedJsonPrintPolicy.h"

template <typename T>
static void Send(const FString& InCorrelationId, const FString& InEventName, const T& InEventData, const FOnEvent& InCallback)
{
	if (const TSharedPtr<FJsonObject> EventJson = FJsonObjectConverter::UStructToJsonObject(InEventData))
	{
		TSharedPtr<FJsonObject> EventPayload = MakeShared<FJsonObject>();
		EventPayload->SetStringField(TEXT("tagName"), InEventName);
		EventPayload->SetObjectField(TEXT("data"), EventJson);

		FString SerializedString;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&SerializedString);
		FJsonSerializer::Serialize(EventPayload, Writer);

		if (SerializedString.Len() > 0)
		{
			InCallback.ExecuteIfBound(InCorrelationId, TEXT("lore:event"), SerializedString);
		}
	}
}

class FLoreSourceControlBranchExplorerDummyController : public ILoreSourceControlBranchExplorerController
{
public:
	FLoreSourceControlBranchExplorerDummyController()
	{
		// Set repository.
		Repository = TEXT("b604975544074888f0c77684a03fffa9");

		// Set working branch to main.
		WorkingBranchId = TEXT("e726318bbc3fd75ac8733a7e030cc35b");

		// Add branches.
		FLoreBranchExplorerBranchData Branch1;
		Branch1.Name = TEXT("main");
		Branch1.Id = TEXT("e726318bbc3fd75ac8733a7e030cc35b");
		Branch1.ParentId = FString();
		Branch1.HeadLocal = TEXT("058ad60beb54500d714716798c9fe1c55c045b308b4d4f7b9193ad06b16c57a1");
		Branch1.HeadRemote = TEXT("3bacce1b3fcc7779fa0059c927f326854254b43bd5c434b6f975eb6d2a681f3a");
		Branch1.BranchPoint = FString();
		Branch1.CreatedAt = FDateTime::FromUnixTimestamp(1760424034);
		Branch1.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b518");
		Branch1.CreatedBy.DisplayName = TEXT("Artie Choke");
		Branches.Add(Branch1.Id, MakeShared<FLoreBranchExplorerBranchData>(Branch1));

		FLoreBranchExplorerBranchData Branch2;
		Branch2.Name = TEXT("release-38");;
		Branch2.Id = TEXT("0199e1e5504e7643ad12aba79e897464");
		Branch2.ParentId = Branch1.Id;
		Branch2.HeadLocal = FString();
		Branch2.HeadRemote = TEXT("aff090199ab757679bd5e6351f695704787d3d87a710c74524e76c8af50dc8c7");
		Branch2.BranchPoint = TEXT("c6714cd2ce069c9140bea9a7d6b0a537831b9afe47c47ea36821d46d5fdcfff5");
		Branch2.CreatedAt = FDateTime::FromUnixTimestamp(1760424325);
		Branch2.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
		Branch2.CreatedBy.DisplayName = TEXT("Chip Munk");
		Branches.Add(Branch2.Id, MakeShared<FLoreBranchExplorerBranchData>(Branch2));

		FLoreBranchExplorerBranchData Branch3;
		Branch3.Name = TEXT("dev");
		Branch3.Id = TEXT("0199e1eb05617b93b6a9bd952bfb30c7");
		Branch3.ParentId = Branch1.Id;
		Branch3.HeadLocal = TEXT("458ecf439624acb3c5a24d25dff916c03d5c8edca758bf0cc74fdacb17b89e83");
		Branch3.HeadRemote = TEXT("458ecf439624acb3c5a24d25dff916c03d5c8edca758bf0cc74fdacb17b89e83");
		Branch3.BranchPoint = TEXT("44eb78aa32601923c8691689c00a23ee5e878c78dd56408fbc9f92a711c0819f");
		Branch3.CreatedAt = FDateTime::FromUnixTimestamp(1760424700);
		Branch3.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
		Branch3.CreatedBy.DisplayName = TEXT("Chip Munk");
		Branches.Add(Branch3.Id, MakeShared<FLoreBranchExplorerBranchData>(Branch3));

		FLoreBranchExplorerBranchData Branch4;
		Branch4.Name = TEXT("dev-no-commit");
		Branch4.Id = TEXT("0199e1f01a837be3a5e8d84d2f9d6a6e");
		Branch4.ParentId = Branch3.Id;
		Branch4.HeadLocal = TEXT("14a8062ab3d36305db1846b5b1fec7d2761d3de46209fa298ed6bc461bac08c5");
		Branch4.HeadRemote = TEXT("14a8062ab3d36305db1846b5b1fec7d2761d3de46209fa298ed6bc461bac08c5");
		Branch4.BranchPoint = TEXT("14a8062ab3d36305db1846b5b1fec7d2761d3de46209fa298ed6bc461bac08c5");
		Branch4.CreatedAt = FDateTime::FromUnixTimestamp(1760425033);
		Branch4.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
		Branch4.CreatedBy.DisplayName = TEXT("Chip Munk");
		Branches.Add(Branch4.Id, MakeShared<FLoreBranchExplorerBranchData>(Branch4));

		FLoreBranchExplorerBranchData Branch5;
		Branch5.Name = TEXT("unpushed");
		Branch5.Id = TEXT("0199e69c69527520a20046a2842fdd54");
		Branch5.ParentId = Branch4.Id;
		Branch5.HeadLocal = TEXT("57eaae79c27694f9f878b272e6781fa4fe141af3485de7cf66304a020765063a");
		Branch5.HeadRemote = FString();
		Branch5.BranchPoint = TEXT("458ecf439624acb3c5a24d25dff916c03d5c8edca758bf0cc74fdacb17b89e83");
		Branch5.CreatedAt = FDateTime::FromUnixTimestamp(1760503434);
		Branch5.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b515");
		Branch5.CreatedBy.DisplayName = TEXT("Cliff Hanger");
		Branches.Add(Branch5.Id, MakeShared<FLoreBranchExplorerBranchData>(Branch5));

		// Add revisions for 'main'.
		{
			FLoreBranchExplorerRevisionData Revision5;
			Revision5.Id = TEXT("3bacce1b3fcc7779fa0059c927f326854254b43bd5c434b6f975eb6d2a681f3a");
			Revision5.BranchId = TEXT("e726318bbc3fd75ac8733a7e030cc35b");
			Revision5.Message = TEXT("Moved plant.");
			Revision5.ParentIdSelf = TEXT("44eb78aa32601923c8691689c00a23ee5e878c78dd56408fbc9f92a711c0819f");
			Revision5.ParentIdMerge = TEXT("4f0a3de4e3340f4a9d2f5e290fba876c99685d14c3a4235fcaebc990d4b7fd1e");
			Revision5.CreatedAt = FDateTime::FromUnixTimestamp(1760424180);
			Revision5.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
			Revision5.CreatedBy.DisplayName = TEXT("Chip Munk");
			Revision5.Number = 5;
			Revisions.Add(Revision5.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision5));

			FLoreBranchExplorerRevisionData Revision3;
			Revision3.Id = TEXT("44eb78aa32601923c8691689c00a23ee5e878c78dd56408fbc9f92a711c0819f");
			Revision3.BranchId = TEXT("e726318bbc3fd75ac8733a7e030cc35b");
			Revision3.Message = TEXT("Added lamp.");
			Revision3.ParentIdSelf = TEXT("c6714cd2ce069c9140bea9a7d6b0a537831b9afe47c47ea36821d46d5fdcfff5");
			Revision3.ParentIdMerge = FString();
			Revision3.CreatedAt = FDateTime::FromUnixTimestamp(1760424155);
			Revision3.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
			Revision3.CreatedBy.DisplayName = TEXT("Chip Munk");
			Revision3.Number = 3;
			Revisions.Add(Revision3.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision3));

			FLoreBranchExplorerRevisionData Revision2;
			Revision2.Id = TEXT("c6714cd2ce069c9140bea9a7d6b0a537831b9afe47c47ea36821d46d5fdcfff5");
			Revision2.BranchId = TEXT("e726318bbc3fd75ac8733a7e030cc35b");
			Revision2.Message = TEXT("Added cabinet.");
			Revision2.ParentIdSelf = TEXT("1fcae0f14ddc3eb834789fb26caef47b07c6e5725c78529b23a48f7d934de201");
			Revision2.ParentIdMerge = FString();
			Revision2.CreatedAt = FDateTime::FromUnixTimestamp(1760424123);
			Revision2.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
			Revision2.CreatedBy.DisplayName = TEXT("Chip Munk");
			Revision2.Number = 2;
			Revisions.Add(Revision2.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision2));

			FLoreBranchExplorerRevisionData Revision1;
			Revision1.Id = TEXT("1fcae0f14ddc3eb834789fb26caef47b07c6e5725c78529b23a48f7d934de201");
			Revision1.BranchId = TEXT("e726318bbc3fd75ac8733a7e030cc35b");
			Revision1.Message = TEXT("Initial snapshot");
			Revision1.ParentIdSelf = FString();
			Revision1.ParentIdMerge = FString();
			Revision1.CreatedAt = FDateTime::FromUnixTimestamp(1760424063);
			Revision1.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b518");
			Revision1.CreatedBy.DisplayName = TEXT("Artie Choke");
			Revision1.Number = 1;
			Revisions.Add(Revision1.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision1));
		}

		// Add revisions for personal branch.
		{
			FLoreBranchExplorerRevisionData Revision4;
			Revision4.Id = TEXT("4f0a3de4e3340f4a9d2f5e290fba876c99685d14c3a4235fcaebc990d4b7fd1e");
			Revision4.BranchId = TEXT("0199e1e30203711082123212b8c4c52f");
			Revision4.Message = TEXT("[Automatic Backup]");
			Revision4.ParentIdSelf = TEXT("44eb78aa32601923c8691689c00a23ee5e878c78dd56408fbc9f92a711c0819f");
			Revision4.ParentIdMerge = FString();
			Revision4.CreatedAt = FDateTime::FromUnixTimestamp(1760424176);
			Revision4.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
			Revision4.CreatedBy.DisplayName = TEXT("Chip Munk");
			Revision4.Number = 4;
			Revisions.Add(Revision4.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision4));
		}

		// Add revisions for local divergent branch.
		{
			FLoreBranchExplorerRevisionData Revision5;
			Revision5.Id = TEXT("058ad60beb54500d714716798c9fe1c55c045b308b4d4f7b9193ad06b16c57a1");
			Revision5.BranchId = TEXT("e726318bbc3fd75ac8733a7e030cc35b");
			Revision5.Message = TEXT("Merged 'dev'.");
			Revision5.ParentIdSelf = TEXT("ba05416911fc38c22367d2a61634cb425dc1625062622997fc5150cb075288b2");
			Revision5.ParentIdMerge = TEXT("458ecf439624acb3c5a24d25dff916c03d5c8edca758bf0cc74fdacb17b89e83");
			Revision5.CreatedAt = FDateTime::FromUnixTimestamp(1760425780);
			Revision5.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
			Revision5.CreatedBy.DisplayName = TEXT("Chip Munk");
			Revision5.Number = 5;
			Revisions.Add(Revision5.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision5));

			FLoreBranchExplorerRevisionData Revision4;
			Revision4.Id = TEXT("ba05416911fc38c22367d2a61634cb425dc1625062622997fc5150cb075288b2");
			Revision4.BranchId = TEXT("e726318bbc3fd75ac8733a7e030cc35b");
			Revision4.Message = TEXT("My network is down so doing a local backup.");
			Revision4.ParentIdSelf = TEXT("44eb78aa32601923c8691689c00a23ee5e878c78dd56408fbc9f92a711c0819f");
			Revision4.ParentIdMerge = FString();
			Revision4.CreatedAt = FDateTime::FromUnixTimestamp(1760424185);
			Revision4.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
			Revision4.CreatedBy.DisplayName = TEXT("Chip Munk");
			Revision4.Number = 4;
			Revisions.Add(Revision4.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision4));
		}

		// Add revisions for 'release-38'.
		{
			FLoreBranchExplorerRevisionData Revision4;
			Revision4.Id = TEXT("aff090199ab757679bd5e6351f695704787d3d87a710c74524e76c8af50dc8c7");
			Revision4.BranchId = TEXT("0199e1e5504e7643ad12aba79e897464");
			Revision4.Message = TEXT("Added office chair.");
			Revision4.ParentIdSelf = TEXT("1d267a3dbf20498018ac99c0e78593a4504b783e823a6df02044323f18853936");
			Revision4.ParentIdMerge = FString();
			Revision4.CreatedAt = FDateTime::FromUnixTimestamp(1760424513);
			Revision4.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
			Revision4.CreatedBy.DisplayName = TEXT("Chip Munk");
			Revision4.Number = 4;
			Revisions.Add(Revision4.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision4));

			FLoreBranchExplorerRevisionData Revision3;
			Revision3.Id = TEXT("1d267a3dbf20498018ac99c0e78593a4504b783e823a6df02044323f18853936");
			Revision3.BranchId = TEXT("0199e1e5504e7643ad12aba79e897464");
			Revision3.Message = TEXT("Added desk.");
			Revision3.ParentIdSelf = TEXT("c6714cd2ce069c9140bea9a7d6b0a537831b9afe47c47ea36821d46d5fdcfff5");
			Revision3.ParentIdMerge = FString();
			Revision3.CreatedAt = FDateTime::FromUnixTimestamp(1760424472);
			Revision3.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
			Revision3.CreatedBy.DisplayName = TEXT("Chip Munk");
			Revision3.Number = 3;
			Revisions.Add(Revision3.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision3));
		}

		// Add revisions for 'dev'.
		{
			FLoreBranchExplorerRevisionData Revision7;
			Revision7.Id = TEXT("458ecf439624acb3c5a24d25dff916c03d5c8edca758bf0cc74fdacb17b89e83");
			Revision7.BranchId = TEXT("0199e1eb05617b93b6a9bd952bfb30c7");
			Revision7.Message = TEXT("Added pink tree.");
			Revision7.ParentIdSelf = TEXT("14a8062ab3d36305db1846b5b1fec7d2761d3de46209fa298ed6bc461bac08c5");
			Revision7.ParentIdMerge = FString();
			Revision7.CreatedAt = FDateTime::FromUnixTimestamp(1760424834);
			Revision7.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
			Revision7.CreatedBy.DisplayName = TEXT("Chip Munk");
			Revision7.Number = 7;
			Revisions.Add(Revision7.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision7));

			FLoreBranchExplorerRevisionData Revision6;
			Revision6.Id = TEXT("14a8062ab3d36305db1846b5b1fec7d2761d3de46209fa298ed6bc461bac08c5");
			Revision6.BranchId = TEXT("0199e1eb05617b93b6a9bd952bfb30c7");
			Revision6.Message = TEXT("Added yellow tree.");
			Revision6.ParentIdSelf = TEXT("9d2b484907cfd6976d1ab55180fd11fc1c08c32be43fdadca2ab0a77bb45bad5");
			Revision6.ParentIdMerge = FString();
			Revision6.CreatedAt = FDateTime::FromUnixTimestamp(1760424813);
			Revision6.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b516");
			Revision6.CreatedBy.DisplayName = TEXT("Justin Time");
			Revision6.Number = 6;
			Revisions.Add(Revision6.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision6));

			FLoreBranchExplorerRevisionData Revision5;
			Revision5.Id = TEXT("9d2b484907cfd6976d1ab55180fd11fc1c08c32be43fdadca2ab0a77bb45bad5");
			Revision5.BranchId = TEXT("0199e1eb05617b93b6a9bd952bfb30c7");
			Revision5.Message = TEXT("Added orange tree.");
			Revision5.ParentIdSelf = TEXT("f4ad2c3f9952c87afb452f1fcef5affea6fb0f07211f4536960d6dea07e42042");
			Revision5.ParentIdMerge = FString();
			Revision5.CreatedAt = FDateTime::FromUnixTimestamp(1760424792);
			Revision5.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b516");
			Revision5.CreatedBy.DisplayName = TEXT("Justin Time");
			Revision5.Number = 5;
			Revisions.Add(Revision5.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision5));

			FLoreBranchExplorerRevisionData Revision4;
			Revision4.Id = TEXT("f4ad2c3f9952c87afb452f1fcef5affea6fb0f07211f4536960d6dea07e42042");
			Revision4.BranchId = TEXT("0199e1eb05617b93b6a9bd952bfb30c7");
			Revision4.Message = TEXT("Added green tree.");
			Revision4.ParentIdSelf = TEXT("44eb78aa32601923c8691689c00a23ee5e878c78dd56408fbc9f92a711c0819f");
			Revision4.ParentIdMerge = FString();
			Revision4.CreatedAt = FDateTime::FromUnixTimestamp(1760424771);
			Revision4.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b514");
			Revision4.CreatedBy.DisplayName = TEXT("Chip Munk");
			Revision4.Number = 4;
			Revisions.Add(Revision4.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision4));
		}

		// Add revisions for 'dev-no-commit'.
		{
			// Nothing to do.
		}

		// Add revisions for 'unpushed'.
		{
			FLoreBranchExplorerRevisionData Revision9;
			Revision9.Id = TEXT("57eaae79c27694f9f878b272e6781fa4fe141af3485de7cf66304a020765063a");
			Revision9.BranchId = TEXT("0199e69c69527520a20046a2842fdd54");
			Revision9.Message = TEXT("Updated documentation.");
			Revision9.ParentIdSelf = TEXT("4dab686e8dd4e848c8da2ff01b7e99b82b8d48daed103c40fcac9de5040f7bd5");
			Revision9.ParentIdMerge = FString();
			Revision9.CreatedAt = FDateTime::FromUnixTimestamp(1760503478);
			Revision9.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b515");
			Revision9.CreatedBy.DisplayName = TEXT("Cliff Hanger");
			Revision9.Number = 9;
			Revisions.Add(Revision9.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision9));

			FLoreBranchExplorerRevisionData Revision8;
			Revision8.Id = TEXT("4dab686e8dd4e848c8da2ff01b7e99b82b8d48daed103c40fcac9de5040f7bd5");
			Revision8.BranchId = TEXT("0199e69c69527520a20046a2842fdd54");
			Revision8.Message = TEXT("Added documentation.");
			Revision8.ParentIdSelf = TEXT("458ecf439624acb3c5a24d25dff916c03d5c8edca758bf0cc74fdacb17b89e83");
			Revision8.ParentIdMerge = FString();
			Revision8.CreatedAt = FDateTime::FromUnixTimestamp(1760503459);
			Revision8.CreatedBy.Id = TEXT("01933f7500697eb499f5333a0755b515");
			Revision8.CreatedBy.DisplayName = TEXT("Cliff Hanger");
			Revision8.Number = 8;
			Revisions.Add(Revision8.Id, MakeShared<FLoreBranchExplorerRevisionData>(Revision8));
		}

		// Add user mappings from id to name.
		Ids.Add(TEXT("01933f7500697eb499f5333a0755b518"), TEXT("Artie Choke"));
		Ids.Add(TEXT("01933f7500697eb499f5333a0755b514"), TEXT("Chip Munk"));
		Ids.Add(TEXT("01933f7500697eb499f5333a0755b515"), TEXT("Cliff Hanger"));
		Ids.Add(TEXT("01933f7500697eb499f5333a0755b516"), TEXT("Justin Time"));
	}

	virtual bool IsAvailableLore() const override
	{
		return true;
	}

	virtual bool IsConsolidatedView() const override
	{
		// Owned by the Lore module, which this module cannot reference
		const IConsoleVariable* ConsolidatedView = IConsoleManager::Get().FindConsoleVariable(TEXT("Lore.BranchExplorer.ConsolidatedView"));
		return ConsolidatedView != nullptr && ConsolidatedView->GetBool();
	}

	virtual bool IsRepositoryRewound(const FString& InRepositoryRoot) const override
	{
		return false;
	}

	virtual bool IsRepositoryModified(const FString& InRepositoryRoot) const override
	{
		return false;
	}

	virtual void TickSourceControl() const override
	{
	}

	virtual void Refresh() override
	{
		// This demo controller isn't backed by a real repository, so there is no root to report.
		OnSourceControlBranchListChanged.Broadcast(FString());
	}

	virtual FString GetUserId() const override
	{
		return TEXT("01933f7500697eb499f5333a0755b514"); // "Chip Munk"
	}

	virtual TArray<FString> GetRepositoryRoots() const override
	{
		return TArray<FString>();
	}

	virtual TArray<TSharedPtr<FLoreBranchExplorerBranchData>> GetBranches() const override
	{
		TArray<TSharedPtr<FLoreBranchExplorerBranchData>> OutArray;
		Branches.GenerateValueArray(OutArray);
		// In this demo the order is important.
		OutArray.Sort([](const TSharedPtr<FLoreBranchExplorerBranchData>& ElementA, const TSharedPtr<FLoreBranchExplorerBranchData>& ElementB)
			{
				return ElementA->Id.Compare(ElementB->Id) > 0;
			});
		return OutArray;
	}

	virtual TArray<FString> GetVisibleArchivedBranchIds() const override
	{
		return TArray<FString>();
	}

	virtual FString GetSelectedBranchId() const override
	{
		return WorkingBranchId;
	}

	virtual TSharedPtr<FLoreBranchExplorerBranchData> GetBranchData(const FString& BranchId) const override
	{
		const TSharedPtr<FLoreBranchExplorerBranchData>* Found = Branches.Find(BranchId);
		if (Found && Found->IsValid())
		{
			return *Found;
		}
		return TSharedPtr<FLoreBranchExplorerBranchData>();
	}

	virtual FString GetLocalRepositoryRoot() const override
	{
		return FString();
	}

	virtual FString GetRepositoryRoot() const override
	{
		return FString();
	}

	virtual FString GetLocalBranchId(const FString& InRepositoryRoot) const override
	{
		return WorkingBranchId;
	}

	virtual FString GetBranchId(const FString& InRepositoryRoot) const override
	{
		return FString();
	}

	virtual FString GetRevisionId(const FString& InRepositoryRoot) const override
	{
		// Latest revision of 'main'
		return TEXT("3bacce1b3fcc7779fa0059c927f326854254b43bd5c434b6f975eb6d2a681f3a");
	}

	virtual FString GetCurrentLocalRevisionId(const FString& InRepositoryRoot) const override
	{
		return GetRevisionId(InRepositoryRoot);
	}

	virtual uint64 GetRevisionNumber(const FString& InRevisionId) const override
	{
		const TSharedPtr<FLoreBranchExplorerRevisionData>* Revision = Revisions.Find(InRevisionId);
		return Revision != nullptr ? static_cast<uint64>((*Revision)->Number) : 0;
	}

	virtual bool IsRewound() const override
	{
		return false;
	}

	virtual int32 GetNumConflictsRemaining() const override
	{
		return 0;
	}

	virtual bool CanSyncToRevision(const FString& InRevisionId, FText* OutErrorMessage = nullptr) const override
	{
		return false;
	}

	virtual void SyncToRevision(const FString& InRevisionId) override
	{
	}

	virtual void RestoreAsLatest(const FString& InRevisionId) override
	{
	}

	virtual FLoreSourceControlAvailable& OnProviderAvailable() override
	{
		return OnSourceControlAvailable;
	}

	virtual FLoreSourceControlUnavailable& OnProviderUnavailable() override
	{
		return OnSourceControlUnavailable;
	}

	virtual FLoreSourceControlModuleChanged& OnModuleChanged() override
	{
		return OnSourceControlModuleChanged;
	}

	virtual FLoreSourceControlBranchListChanged& OnBranchListChanged() override
	{
		return OnSourceControlBranchListChanged;
	}

	virtual FLoreSourceControlBranchHighlighted& OnBranchHighlighted() override
	{
		return OnSourceControlBranchHighlighted;
	}

	virtual FLoreSourceControlBranchSwitched& OnBranchSwitched() override
	{
		return OnSourceControlBranchSwitched;
	}

	virtual FLoreSourceControlBranchSynced& OnBranchSynced() override
	{
		return OnSourceControlBranchSynced;
	}

	virtual FLoreSourceControlBranchCreated& OnBranchCreated() override
	{
		return OnSourceControlBranchCreated;
	}

	virtual FLoreSourceControlBranchDeleted& OnBranchDeleted() override
	{
		return OnSourceControlBranchDeleted;
	}

	virtual FLoreSourceControlBranchCommitted& OnBranchCommitted() override
	{
		return OnSourceControlBranchCommitted;
	}

	virtual FLoreSourceControlBranchPushed& OnBranchPushed() override
	{
		return OnSourceControlBranchPushed;
	}

	virtual FLoreSourceControlCultureChanged& OnCultureChanged() override
	{
		return OnSourceControlCultureChanged;
	}

	virtual FLoreSourceControlRewoundStateChanged& OnRewoundStateChanged() override
	{
		return OnSourceControlRewoundStateChanged;
	}

	virtual void HighlightBranch(const TSharedRef<FLoreBranchExplorerBranchData> InHighlightedBranch) override
	{
	}

	virtual bool SwitchRepository(const FString& InRepositoryRoot) override
	{
		return true;
	}

	virtual bool CanSwitchRepository(const FString& InRepositoryRoot) const override
	{
		return true;
	}

	virtual bool SwitchBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch) override
	{
		WorkingBranchId = InTargetBranch->Id;
		OnSourceControlBranchSwitched.Broadcast(FString(), WorkingBranchId, InTargetBranch->HeadLocal);
		return true;
	}

	virtual bool CanSwitchBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch, FText* OutErrorMessage /* = nullptr */) const override
	{
		return true;
	}

	virtual void Invoke(const FString& InCorrelationId, const FString& InMethod, const FString& InArgs, const FOnEvent& InCallback) override
	{
		if (InMethod == TEXT("lore_branch_list"))
		{
			FBranchListArgs BranchListArgs;
			if (ensure(FJsonObjectConverter::JsonObjectStringToUStruct(InArgs, &BranchListArgs)))
			{
				// Local branches.
				{
					FUrcBranchListBeginEventData BeginEventData = { EUrcBranchLocation::local };
					Send(InCorrelationId, TEXT("branchListBegin"), BeginEventData, InCallback);

					uint64 Count = 0;
					for (auto& Entry : Branches)
					{
						if (Entry.Value->HeadLocal != FString())
						{
							FUrcBranchListEntryEventData EntryEventData = {};
							EntryEventData.Location = EUrcBranchLocation::local;
							EntryEventData.Id = Entry.Value->Id;
							EntryEventData.Name = Entry.Value->Name;
							EntryEventData.Category = FString();
							EntryEventData.Latest = Entry.Value->HeadLocal;
							EntryEventData.Stack = (Entry.Value->ParentId != FString())
								? TArray{ FUrcBranchPoint{ Entry.Value->ParentId, Entry.Value->BranchPoint } }
								: TArray<FUrcBranchPoint>();
							EntryEventData.Creator = Entry.Value->CreatedBy.Id;
							EntryEventData.Created = Entry.Value->CreatedAt.ToUnixTimestamp();
							EntryEventData.IsCurrent = (Entry.Value->Name == TEXT("main"));
							Send(InCorrelationId, TEXT("branchListEntry"), EntryEventData, InCallback);

							++Count;
						}
					}

					FUrcBranchListEndEventData EndEventData = { EUrcBranchLocation::local, Count };
					Send(InCorrelationId, TEXT("branchListEnd"), EndEventData, InCallback);
				}

				// Remote branches.
				{
					FUrcBranchListBeginEventData BeginEventData = { EUrcBranchLocation::remote };
					Send(InCorrelationId, TEXT("branchListBegin"), BeginEventData, InCallback);

					uint64 Count = 0;
					for (auto& Entry : Branches)
					{
						if (Entry.Value->HeadRemote != FString())
						{
							FUrcBranchListEntryEventData EntryEventData = {};
							EntryEventData.Location = EUrcBranchLocation::remote;
							EntryEventData.Id = Entry.Value->Id;
							EntryEventData.Name = Entry.Value->Name;
							EntryEventData.Category = FString();
							EntryEventData.Latest = Entry.Value->HeadRemote;
							EntryEventData.Stack = (Entry.Value->ParentId != FString())
								? TArray{ FUrcBranchPoint{ Entry.Value->ParentId, Entry.Value->BranchPoint } }
								: TArray<FUrcBranchPoint>();
							EntryEventData.Creator = Entry.Value->CreatedBy.Id;
							EntryEventData.Created = Entry.Value->CreatedAt.ToUnixTimestamp();
							EntryEventData.IsCurrent = (Entry.Value->Name == TEXT("main"));
							Send(InCorrelationId, TEXT("branchListEntry"), EntryEventData, InCallback);

							++Count;
						}
					}

					FUrcBranchListEndEventData EndEventData = { EUrcBranchLocation::remote, Count };
					Send(InCorrelationId, TEXT("branchListEnd"), EndEventData, InCallback);
				}
			}

			FUrcCompleteEventData CompleteEventData;
			CompleteEventData.Status = 0; // success
			Send(InCorrelationId, TEXT("complete"), CompleteEventData, InCallback);

			FUrcEndEventData EndEventData;
			Send(InCorrelationId, TEXT("end"), EndEventData, InCallback);
		}
		if (InMethod == TEXT("lore_revision_history"))
		{
			FRevisionHistoryArgs RevisionHistoryArgs;
			if (ensure(FJsonObjectConverter::JsonObjectStringToUStruct(InArgs, &RevisionHistoryArgs)))
			{
				const FString Branch = (RevisionHistoryArgs.Branch != FString()) ? RevisionHistoryArgs.Branch : TEXT("main");

				FString BranchId;
				FString Revision;
				for (auto& Entry : Branches)
				{
					if (Entry.Value->Name == Branch || Entry.Value->Id == Branch)
					{
						if (RevisionHistoryArgs.OnlyLocal)
						{
							BranchId = Entry.Value->Id;
							Revision = Entry.Value->HeadLocal;
							break;
						}
						else if (RevisionHistoryArgs.OnlyRemote)
						{
							BranchId = Entry.Value->Id;
							Revision = Entry.Value->HeadRemote;
							break;
						}
						else
						{
							BranchId = Entry.Value->Id;
							if (Entry.Value->HeadRemote != FString())
							{
								Revision = Entry.Value->HeadRemote;
							}
							else if (Entry.Value->HeadLocal != FString())
							{
								Revision = Entry.Value->HeadLocal;
							}
							else
							{
								Revision = FString();
							}
							break;
						}
					}
				}

				FUrcRevisionHistoryEventData HistoryEventData = { Repository, BranchId };
				Send(InCorrelationId, TEXT("revisionHistory"), HistoryEventData, InCallback);
				
				while (Revision != FString())
				{
					TSharedPtr<FLoreBranchExplorerRevisionData> RevisionData = Revisions[Revision];

					FUrcRevisionHistoryEntryEventData EntryEventData;
					EntryEventData.Revision = RevisionData->Id;
					EntryEventData.RevisionNumber = RevisionData->Number;
					EntryEventData.Parent[0] = RevisionData->ParentIdSelf;
					EntryEventData.Parent[1] = RevisionData->ParentIdMerge;
					Send(InCorrelationId, TEXT("revisionHistoryEntry"), EntryEventData, InCallback);

					FString Message = (RevisionData)->Message;
					FUrcMetadata MetadataEventData1 = { TEXT("message"), { TEXT("string"), Message } };
					Send(InCorrelationId, TEXT("metadata"), MetadataEventData1, InCallback);

					FString Timestamp = FString::Printf(TEXT("%llu"), (RevisionData)->CreatedAt.ToUnixTimestamp());
					FUrcMetadata MetadataEventData2 = { FString(TEXT("timestamp")), { TEXT("numeric"), Timestamp } };
					Send(InCorrelationId, TEXT("metadata"), MetadataEventData2, InCallback);

					FString CreatedBy = (RevisionData)->CreatedBy.Id;
					FUrcMetadata MetadataEventData3 = { FString(TEXT("created-by")), { TEXT("string"), CreatedBy } };
					Send(InCorrelationId, TEXT("metadata"), MetadataEventData3, InCallback);

					FString CommittedBy = (RevisionData)->CreatedBy.Id;
					FUrcMetadata MetadataEventData4 = { FString(TEXT("committed-by")), { TEXT("string"), CommittedBy } };
					Send(InCorrelationId, TEXT("metadata"), MetadataEventData4, InCallback);

					FString RevisionBranch = (RevisionData)->BranchId;
					FUrcMetadata MetadataEventData5 = { FString(TEXT("branch")), { TEXT("context"), RevisionBranch } };
					Send(InCorrelationId, TEXT("metadata"), MetadataEventData5, InCallback);

					Revision = RevisionData->ParentIdSelf;
				}
			}

			FUrcCompleteEventData CompleteEventData;
			CompleteEventData.Status = 0; // success
			Send(InCorrelationId, TEXT("complete"), CompleteEventData, InCallback);

			FUrcEndEventData EndEventData;
			Send(InCorrelationId, TEXT("end"), EndEventData, InCallback);
		}
		if (InMethod == TEXT("lore_revision_info"))
		{
			FRevisionInfoArgs RevisionInfoArgs;
			if (ensure(FJsonObjectConverter::JsonObjectStringToUStruct(InArgs, &RevisionInfoArgs)))
			{
				if (TSharedPtr<FLoreBranchExplorerRevisionData>* RevisionData = Revisions.Find(RevisionInfoArgs.Revision))
				{
					FUrcRevisionInfoEventData InfoEventData;
					InfoEventData.Repository = Repository;
					InfoEventData.Revision = (*RevisionData)->Id;
					InfoEventData.RevisionNumber = (*RevisionData)->Number;
					InfoEventData.Parent[0] = (*RevisionData)->ParentIdSelf;
					InfoEventData.Parent[1] = (*RevisionData)->ParentIdMerge;
					Send(InCorrelationId, TEXT("revisionInfo"), InfoEventData, InCallback);

					FString Message = (*RevisionData)->Message;
					FUrcMetadata MetadataEventData1 = { TEXT("message"), { TEXT("string"), Message } };
					Send(InCorrelationId, TEXT("metadata"), MetadataEventData1, InCallback);

					FString Timestamp = FString::Printf(TEXT("%llu"), (*RevisionData)->CreatedAt.ToUnixTimestamp());
					FUrcMetadata MetadataEventData2 = { FString(TEXT("timestamp")), { TEXT("numeric"), Timestamp } };
					Send(InCorrelationId, TEXT("metadata"), MetadataEventData2, InCallback);

					FString CreatedBy = (*RevisionData)->CreatedBy.Id;
					FUrcMetadata MetadataEventData3 = { FString(TEXT("created-by")), { TEXT("string"), CreatedBy } };
					Send(InCorrelationId, TEXT("metadata"), MetadataEventData3, InCallback);

					FString CommittedBy = (*RevisionData)->CreatedBy.Id;
					FUrcMetadata MetadataEventData4 = { FString(TEXT("committed-by")), { TEXT("string"), CommittedBy } };
					Send(InCorrelationId, TEXT("metadata"), MetadataEventData4, InCallback);

					FString RevisionBranch = (*RevisionData)->BranchId;
					FUrcMetadata MetadataEventData5 = { FString(TEXT("branch")), { TEXT("context"), RevisionBranch } };
					Send(InCorrelationId, TEXT("metadata"), MetadataEventData5, InCallback);
				}
			}

			FUrcCompleteEventData CompleteEventData;
			CompleteEventData.Status = 0; // success
			Send(InCorrelationId, TEXT("complete"), CompleteEventData, InCallback);

			FUrcEndEventData EndEventData;
			Send(InCorrelationId, TEXT("end"), EndEventData, InCallback);
		}
		if (InMethod == TEXT("lore_auth_user_info"))
		{
			FAuthUserInfoArgs AuthUserInfoArgs;
			if (ensure(FJsonObjectConverter::JsonObjectStringToUStruct(InArgs, &AuthUserInfoArgs)))
			{
				TArray<FAuthUserInfoEventData> AuthUserInfoEvents;
				for (const auto& Id : AuthUserInfoArgs.Ids)
				{
					if (const FString* Name = Ids.Find(Id))
					{
						AuthUserInfoEvents.Add(FAuthUserInfoEventData{ Id, *Name });
					}
				}

				for (const auto& AuthUserInfoEvent : AuthUserInfoEvents)
				{
					Send(InCorrelationId, TEXT("authUserInfo"), AuthUserInfoEvent, InCallback);
				}
			}

			FUrcCompleteEventData CompleteEventData;
			CompleteEventData.Status = 0; // success
			Send(InCorrelationId, TEXT("complete"), CompleteEventData, InCallback);

			FUrcEndEventData EndEventData;
			Send(InCorrelationId, TEXT("end"), EndEventData, InCallback);
		}
	}

	virtual void DockTabInLayout() override
	{
	}

	virtual bool CanCreateBranch(const FString& InRepositoryRoot, FText* OutErrorMessage = nullptr) const override
	{
		return false;
	}

	virtual void CanCreateBranchWithNameAsync(const FString& InRepositoryRoot, const FString& InBranchName, const FOnCanCreateBranch& InCallback) const override
	{
		InCallback.ExecuteIfBound(false, FText::GetEmpty());
	}

	virtual bool CreateBranch(const FString& InRepositoryRoot, const FString& InBranchName, const FString& InParentBranchId) override
	{
		return false;
	}

	virtual bool CanMergeBranch(const TSharedPtr<FLoreBranchExplorerBranchData> InMergingBranch, FText* OutErrorMessage /* = nullptr */) const override
	{
		return false;
	}

	virtual bool CanMergeFromBranch(const TSharedPtr<FLoreBranchExplorerBranchData> InMergingBranch, FText* OutErrorMessage /* = nullptr */) const override
	{
		return false;
	}

	virtual bool MergeBranch(const TSharedRef<FLoreBranchExplorerBranchData> InMergingBranch, bool bArchiveSourceAfterMerge /* = false */) override
	{
		return false;
	}

	virtual FText GetBranchDisplayName(const FString& InRepositoryRoot, const FString& InBranchId) const override
	{
		const TSharedPtr<FLoreBranchExplorerBranchData> BranchData = GetBranchData(InBranchId);
		return BranchData.IsValid() ? FText::FromString(BranchData->Name) : FText::GetEmpty();
	}

	virtual void SetPersistentExpandedBranchIds(const TArray<FString>& InExpandedBranchIds)
	{
	}

	virtual bool GetPersistentExpandedBranchIds(TArray<FString>& OutExpandedBranchIds) const
	{
		return false;
	}

	virtual TSharedRef<FLoreBranchExplorerFilter> GetViewFilter() override
	{
		if (!ViewFilter.IsValid())
		{
			ViewFilter = MakeShared<FLoreBranchExplorerFilter>();
		}
		return ViewFilter.ToSharedRef();
	}

	virtual TArray<FLoreBranchExplorerUserData> GetPersonalBranchOwners() override
	{
		return PersonalBranchOwners;
	}

	virtual bool CanArchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch, FText* OutErrorMessage /* = nullptr */) const override
	{
		return false;
	}

	virtual void ArchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch) override
	{
	}

	virtual bool CanUnarchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch, FText* OutErrorMessage /* = nullptr */) const override
	{
		return false;
	}

	virtual void UnarchiveBranch(const TSharedRef<FLoreBranchExplorerBranchData> InTargetBranch) override
	{
	}

	virtual void RequestBranchHistory(const FString& InBranchId) override
	{
		HistoryBranchId = InBranchId;

		TArray<TSharedPtr<FLoreBranchExplorerRevisionData>> HistoryRevisions;
		for (const TPair<FString, TSharedPtr<FLoreBranchExplorerRevisionData>>& Entry : Revisions)
		{
			if (Entry.Value->BranchId == InBranchId)
			{
				HistoryRevisions.Add(Entry.Value);
			}
		}
		HistoryRevisions.Sort([](const TSharedPtr<FLoreBranchExplorerRevisionData>& Lhs, const TSharedPtr<FLoreBranchExplorerRevisionData>& Rhs)
		{
			return Lhs->Number > Rhs->Number;
		});

		OnSourceControlBranchHistoryChanged.Broadcast(HistoryBranchId, HistoryRevisions);
	}

	virtual bool RequestNextBranchHistoryPage() override
	{
		return false;
	}

	virtual FString GetBranchHistoryBranchId() const override
	{
		return HistoryBranchId;
	}

	virtual bool IsBranchHistoryLoading() const override
	{
		return false;
	}

	virtual FLoreSourceControlBranchExplorerHistoryChanged& OnBranchHistoryChanged() override
	{
		return OnSourceControlBranchHistoryChanged;
	}

	virtual void SwitchView(ELoreBranchExplorerView InView) override
	{
		if (InView != CurrentView)
		{
			CurrentView = InView;
			OnViewSwitchedDelegate.Broadcast(CurrentView);
		}
	}

	virtual ELoreBranchExplorerView GetCurrentView() const override
	{
		return CurrentView;
	}

	virtual void ShowRevisionInView(ELoreBranchExplorerView InView, const FString& InBranchId, const FString& InRevisionId) override
	{
		SwitchView(InView);
		if (InRevisionId != GetSelectedRevisionId())
		{
			SelectRevision(InBranchId, InRevisionId);
		}
		OnViewRevisionChangedDelegate.Broadcast(InView, InBranchId, InRevisionId);
	}

	virtual void SelectRevision(const FString& InBranchId, const FString& InRevisionId) override
	{
		if (InBranchId != SelectedRevisionBranchId || InRevisionId != SelectedRevisionId)
		{
			SelectedRevisionBranchId = InBranchId;
			SelectedRevisionId = InRevisionId;
			OnSourceControlRevisionSelected.Broadcast(SelectedRevisionBranchId, SelectedRevisionId);
		}
	}

	virtual FString GetSelectedRevisionBranchId() const override
	{
		return SelectedRevisionBranchId;
	}

	virtual FString GetSelectedRevisionId() const override
	{
		return SelectedRevisionId;
	}

	virtual void RequestRevisionDetails(const FString& InBranchId, const FString& InRevisionId) override
	{
		// Dummy revisions change no files
		if (const TSharedPtr<FLoreBranchExplorerRevisionData> Revision = Revisions.FindRef(InRevisionId))
		{
			if (!Revision->Files.IsSet())
			{
				Revision->Files.Emplace();
			}
		}
		OnSourceControlRevisionDetailsChanged.Broadcast(InRevisionId);
	}

	virtual TSharedPtr<FLoreBranchExplorerRevisionData> FindRevision(const FString& InBranchId, const FString& InRevisionId) const override
	{
		return Revisions.FindRef(InRevisionId);
	}

	virtual bool IsRevisionLoading(const FString& InRevisionId) const override
	{
		return false;
	}

	virtual bool IsRevisionFilesLoading(const FString& InRevisionId) const override
	{
		return false;
	}

	virtual FLoreSourceControlBranchExplorerRevisionSelected& OnRevisionSelected() override
	{
		return OnSourceControlRevisionSelected;
	}

	virtual FLoreSourceControlBranchExplorerRevisionDetailsChanged& OnRevisionDetailsChanged() override
	{
		return OnSourceControlRevisionDetailsChanged;
	}

	virtual FLoreBranchExplorerViewSwitched& OnViewSwitched() override
	{
		return OnViewSwitchedDelegate;
	}

	virtual FLoreBranchExplorerViewRevisionChanged& OnViewRevisionChanged() override
	{
		return OnViewRevisionChangedDelegate;
	}

private:
	FString Repository;
	FString WorkingBranchId;
	TMap<FString, TSharedPtr<FLoreBranchExplorerBranchData>> Branches;
	TMap<FString, TSharedPtr<FLoreBranchExplorerRevisionData>> Revisions;
	TMap<FString, FString> Ids;
	TSharedPtr<FLoreBranchExplorerFilter> ViewFilter;
	TArray<FLoreBranchExplorerUserData> PersonalBranchOwners;

	FLoreSourceControlAvailable OnSourceControlAvailable;
	FLoreSourceControlUnavailable OnSourceControlUnavailable;
	FLoreSourceControlModuleChanged OnSourceControlModuleChanged;
	FLoreSourceControlBranchListChanged OnSourceControlBranchListChanged;
	FLoreSourceControlBranchHighlighted OnSourceControlBranchHighlighted;
	FLoreSourceControlBranchSwitched OnSourceControlBranchSwitched;
	FLoreSourceControlBranchSynced OnSourceControlBranchSynced;
	FLoreSourceControlBranchCreated OnSourceControlBranchCreated;
	FLoreSourceControlBranchDeleted OnSourceControlBranchDeleted;
	FLoreSourceControlBranchCommitted OnSourceControlBranchCommitted;
	FLoreSourceControlBranchPushed OnSourceControlBranchPushed;
	FLoreSourceControlCultureChanged OnSourceControlCultureChanged;
	FLoreSourceControlRewoundStateChanged OnSourceControlRewoundStateChanged;
	FLoreSourceControlBranchExplorerHistoryChanged OnSourceControlBranchHistoryChanged;
	FLoreSourceControlBranchExplorerRevisionSelected OnSourceControlRevisionSelected;
	FLoreSourceControlBranchExplorerRevisionDetailsChanged OnSourceControlRevisionDetailsChanged;
	FLoreBranchExplorerViewSwitched OnViewSwitchedDelegate;
	FLoreBranchExplorerViewRevisionChanged OnViewRevisionChangedDelegate;
	FString HistoryBranchId;
	ELoreBranchExplorerView CurrentView = ELoreBranchExplorerView::RevisionHistory;
	FString SelectedRevisionBranchId;
	FString SelectedRevisionId;
};

TSharedPtr<ILoreSourceControlBranchExplorerController> LoreSourceControlBranchExplorerDummyController::Get()
{
	static TSharedPtr<ILoreSourceControlBranchExplorerController> Controller = MakeShared<FLoreSourceControlBranchExplorerDummyController>();
	return Controller;
}
