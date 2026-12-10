// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SCommonOutliner.h"

#include "AnimNextAssetWorkspaceAssetUserData.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "SAssetDropTarget.h"
#include "SSceneOutliner.h"
#include "SOutlinerTreeView.h"
#include "ISceneOutlinerTreeItem.h"
#include "SceneOutlinerStandaloneTypes.h"
#include "IWorkspaceEditorModule.h"
#include "UncookedOnlyUtils.h"
#include "WorkspaceAssetRegistryInfo.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "OutlinerEntryItem.h"

#define LOCTEXT_NAMESPACE "SCommonOutliner"

namespace UE::UAF::Editor
{

// Attempt to recursively find scene outliner item matching InFilter
static FSceneOutlinerTreeItemPtr FindEntryItem(const FSceneOutlinerTreeItemPtr& InItem, const FEntrySelectionFilter& InFilter)
{
	if (!InItem.IsValid())
	{
		return nullptr;
	}

	if (const FOutlinerEntryItem* EntryItem = InItem->CastTo<FOutlinerEntryItem>())
	{
		if (InFilter(*EntryItem))
		{
			return InItem;
		}
	}

	for (const TWeakPtr<ISceneOutlinerTreeItem>& WeakChild : InItem->GetChildren())
	{
		if (const FSceneOutlinerTreeItemPtr FoundItem = FindEntryItem(WeakChild.Pin(), InFilter))
		{
			return FoundItem;
		}
	}

	return nullptr;
}

void SCommonOutliner::SetAssets(TConstArrayView<TSoftObjectPtr<UUAFRigVMAsset>> InAssets)
{
	for(const TSoftObjectPtr<UUAFRigVMAsset>& CurrentSoftAsset : Assets)
	{
		if(UUAFRigVMAsset* CurrentAsset = CurrentSoftAsset.Get())
		{
			UnregisterAssetDelegates(CurrentAsset);
		}
	}

	Assets = InAssets;

	for(const TSoftObjectPtr<UUAFRigVMAsset>& NewSoftAsset : InAssets)
	{
		if(UUAFRigVMAsset* NewAsset = NewSoftAsset.Get())
		{
			RegisterAssetDelegates(NewAsset);
		}
	}

	FullRefresh();
}

void SCommonOutliner::UpdateAssets()
{
	TArray<FSoftObjectPath> AssetsToAsyncLoad;
	TArray<TSoftObjectPtr<UUAFRigVMAsset>> ExportAssets;

	auto HandleAssetPath = [this, &AssetsToAsyncLoad, &ExportAssets](const FSoftObjectPath& Path)
	{
		ExportAssets.Add(TSoftObjectPtr<UUAFRigVMAsset>(Path));

		if (Path.ResolveObject() == nullptr)
		{
			AssetsToAsyncLoad.Add(Path);
		}
	};

	if (FWorkspaceOutlinerAssetReferenceItemData::IsAssetReference(Export)
		|| FWorkspaceOutlinerGroupItemData::IsGroupItem(Export)
		|| FAnimNextCollapseGraphsOutlinerDataBase::IsCollapsedGraphBase(Export))
	{
		// Reference item
		TArray<FSoftObjectPath> AssetPaths;
		Export.GetAssetPaths(AssetPaths);

		for (const FSoftObjectPath& Path : AssetPaths)
		{
			HandleAssetPath(Path);
		}
	}
	else
	{
		const FSoftObjectPath FirstAssetPath = Export.GetFirstAssetPath();
		if(FirstAssetPath.IsAsset())
		{
			HandleAssetPath(FirstAssetPath);
		}
		else if(Export.HasData() && Export.GetData().GetScriptStruct()->IsChildOf(FAnimNextAssetEntryOutlinerData::StaticStruct()))
		{
			const FAnimNextAssetEntryOutlinerData& EntryData = Export.GetData().Get<FAnimNextAssetEntryOutlinerData>();
			if(EntryData.SoftEntryPtr.IsValid())
			{
				if(UUAFRigVMAsset* Asset = EntryData.GetEntry()->GetTypedOuter<UUAFRigVMAsset>())
				{
					HandleAssetPath(Asset);
				}
			}
		}
	}

	SetAssets(ExportAssets);

	// Try async load any missing assets
	for(const FSoftObjectPath& AssetPath : AssetsToAsyncLoad)
	{
		TWeakPtr<SCommonOutliner> WeakOutliner = StaticCastSharedRef<SCommonOutliner>(AsShared());

		AssetPath.LoadAsync(FLoadSoftObjectPathAsyncDelegate::CreateLambda([WeakOutliner](const FSoftObjectPath& InSoftObjectPath, UObject* InObject)
		{
			UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(InObject);
			if(Asset == nullptr)
			{
				return;
			}

			TSharedPtr<SCommonOutliner> PinnedVariablesOutliner = WeakOutliner.Pin();
			if(!PinnedVariablesOutliner.IsValid())
			{
				return;
			}

			PinnedVariablesOutliner->HandleAssetLoaded(InSoftObjectPath, Asset);
		}));
	}
}

void SCommonOutliner::Construct(const FArguments& InArgs, const FSceneOutlinerInitializationOptions& InitOptions)
{
	BindAssetDelegate = InArgs._BindAssetDelegate;
	UnbindAssetDelegate = InArgs._UnbindAssetDelegate;
	
	// Either both bounds, or none at all
	ensure((BindAssetDelegate.IsBound() && UnbindAssetDelegate.IsBound()) || (!BindAssetDelegate.IsBound() && !UnbindAssetDelegate.IsBound()));

	SSceneOutliner::Construct(SSceneOutliner::FArguments(), InitOptions);
}

void SCommonOutliner::SetExport(const FWorkspaceOutlinerItemExport& InExport)
{
	Export = InExport;

	UpdateAssets();
}

void SCommonOutliner::HandleAssetLoaded(const FSoftObjectPath& InSoftObjectPath, UUAFRigVMAsset* InAsset)
{
	if(InAsset && Assets.Contains(TSoftObjectPtr<UUAFRigVMAsset>(InAsset)))
	{
		RegisterAssetDelegates(InAsset);

		FullRefresh();
	}
}

void SCommonOutliner::RegisterAssetDelegates(const UUAFRigVMAsset* InAsset)
{
	// Bind for any modification callbacks
	UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(InAsset);
	if(EditorData != nullptr)
	{
		BindAssetDelegate.ExecuteIfBound(EditorData);

		for (const TObjectPtr<UUAFRigVMAssetEntry>& Entry : EditorData->Entries)
		{
			if (UUAFSharedVariablesEntry* SharedVariablesEntry = Cast<UUAFSharedVariablesEntry>(Entry.Get()))
			{
				if (TObjectPtr<const UUAFSharedVariables> SharedVariablesAsset = SharedVariablesEntry->GetAsset())
				{
					RegisterAssetDelegates(SharedVariablesAsset);
					Assets.AddUnique(Cast<UUAFRigVMAsset>(const_cast<UUAFSharedVariables*>(SharedVariablesAsset.Get())));
				}
			}
		}
	}
}

void SCommonOutliner::UnregisterAssetDelegates(const UUAFRigVMAsset* InAsset)
{
	UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(InAsset);
	if(EditorData != nullptr)
	{
		UnbindAssetDelegate.ExecuteIfBound(EditorData);

		for (const TObjectPtr<UUAFRigVMAssetEntry>& Entry : EditorData->Entries)
		{
			if (UUAFSharedVariablesEntry* SharedVariablesEntry = Cast<UUAFSharedVariablesEntry>(Entry.Get()))
			{
				if (TObjectPtr<const UUAFSharedVariables> SharedVariablesAsset = SharedVariablesEntry->GetAsset())
				{
					UnregisterAssetDelegates(SharedVariablesAsset);
				}
			}
		}
	}
}

void SCommonOutliner::SetHighlightedItem(FSceneOutlinerTreeItemPtr Item) const
{
	GetTreeView()->Private_SetItemHighlighted(Item, true);
}

void SCommonOutliner::ClearHighlightedItem(FSceneOutlinerTreeItemPtr Item) const
{
	GetTreeView()->Private_SetItemHighlighted(Item, false);
}

bool SCommonOutliner::HasAssets() const
{
	return Assets.Num() > 0;
}

void SCommonOutliner::RequestSelectEntry(FEntrySelectionFilter InFilter)
{
	PendingSelectFilter = MoveTemp(InFilter);
	PendingSelectAttempts = 0;
}

void SCommonOutliner::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SSceneOutliner::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	if (!PendingSelectFilter.IsSet())
	{
		return;
	}

	TrySelectPendingEntry();

	// Limit selection attempts in case request was invalid
	static constexpr int32 MaxPendingSelectAttempts = 4;
	if (PendingSelectFilter.IsSet() && ++PendingSelectAttempts > MaxPendingSelectAttempts)
	{
		PendingSelectFilter.Reset();
	}
}

void SCommonOutliner::TrySelectPendingEntry()
{
	FSceneOutlinerTreeItemPtr FoundItem;
	for (const FSceneOutlinerTreeItemPtr& RootItem : GetTreeView()->GetRootItems())
	{
		FoundItem = FindEntryItem(RootItem, *PendingSelectFilter);
		if (FoundItem.IsValid())
		{
			break;
		}
	}

	if (!FoundItem.IsValid())
	{
		return;
	}

	ScrollItemIntoView(FoundItem);

	PendingSelectFilter.Reset();

	// The outliner drops Direct and the mode drops OnMouseClick, so this is the only signal that reaches the details sync.
	ClearSelection();
	SetItemSelection(FoundItem, true, ESelectInfo::OnNavigation);
}
}

#undef LOCTEXT_NAMESPACE
