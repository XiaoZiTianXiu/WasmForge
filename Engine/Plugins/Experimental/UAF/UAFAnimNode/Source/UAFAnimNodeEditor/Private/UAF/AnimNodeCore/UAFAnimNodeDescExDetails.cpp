// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNodeDescExDetails.h"

#include "AssetRegistry/AssetData.h"
#include "DetailWidgetRow.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "IPropertyUtilities.h"
#include "InstancedStructDetails.h"
#include "ScopedTransaction.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFModifierListController.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasParameterBindings.h"
#include "UAFAnimNodeDescFactory.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "UAFAnimNodeDescExDetails"

namespace UE::UAF::AnimNodeEditor
{
	//////////////////////////////////////////////////////////////////////////
	// Base node inner-property builder
	//
	// Shows the base node desc's inner properties as children, but hides the asset property in-place: that
	// property is instead edited via the header-row asset selector. The property to hide is reported by the
	// node type itself through IUAFAnimNodeDescHasAsset::GetAssetPropertyName().
	class FBaseNodeDataDetails : public FInstancedStructDataDetails
	{
	public:
		explicit FBaseNodeDataDetails(TSharedPtr<IPropertyHandle> InStructProperty)
			: FInstancedStructDataDetails(InStructProperty)
			, StructPropertyHandle(InStructProperty)
		{
		}

		virtual void OnChildRowAdded(IDetailPropertyRow& ChildRow) override
		{
			if (TSharedPtr<IPropertyHandle> ChildHandle = ChildRow.GetPropertyHandle())
			{
				if (const FProperty* Property = ChildHandle->GetProperty())
				{
					if (Property->GetFName() == GetAssetPropertyName())
					{
						// Edited via the header asset selector instead
						ChildRow.Visibility(EVisibility::Collapsed);
					}
				}
			}
		}

	private:
		// Resolves the (common) base node desc's asset property name, or NAME_None if there's no asset-backed
		// type / the selection's types differ.
		FName GetAssetPropertyName() const
		{
			FName AssetPropertyName = NAME_None;
			bool bFirst = true;

			if (StructPropertyHandle.IsValid() && StructPropertyHandle->IsValidHandle())
			{
				StructPropertyHandle->EnumerateConstRawData([&AssetPropertyName, &bFirst](const void* RawData, const int32, const int32)
					{
						FName ThisName = NAME_None;
						if (const FInstancedStruct* InstancedStruct = static_cast<const FInstancedStruct*>(RawData))
						{
							if (const FUAFAnimNodeDesc* Desc = InstancedStruct->GetPtr<FUAFAnimNodeDesc>())
							{
								if (const IUAFAnimNodeDescHasAsset* HasAsset = Cast<IUAFAnimNodeDescHasAsset>(Desc))
								{
									ThisName = HasAsset->GetAssetPropertyName();
								}
							}
						}

						if (bFirst)
						{
							AssetPropertyName = ThisName;
							bFirst = false;
						}
						else if (AssetPropertyName != ThisName)
						{
							AssetPropertyName = NAME_None;
							return false;
						}
						return true;
					});
			}

			return AssetPropertyName;
		}

		TSharedPtr<IPropertyHandle> StructPropertyHandle;
	};

	static const TArray<TSoftObjectPtr<const UScriptStruct>>& GetBaseNodeAllowedStructs()
	{
		// Static to compute it only once
		static TArray<TSoftObjectPtr<const UScriptStruct>> CachedAllowedStructs;

		if (CachedAllowedStructs.IsEmpty())
		{
			for (TObjectIterator<UScriptStruct> StructIt; StructIt; ++StructIt)
			{
				// Hidden marks the non-instantiable bases, FUAFAnimNodeDesc itself among them.
				if (StructIt->IsChildOf<FUAFAnimNodeDesc>() && !StructIt->HasMetaData(TEXT("Hidden")))
				{
					uint32 NumChildren = 0;

					for (const FProperty* Property = StructIt->PropertyLink; Property != nullptr; Property = Property->PropertyLinkNext)
					{
						if (Property->GetCPPType() == TEXT("FInstancedStruct") && Property->GetMetaData(TEXT("BaseStruct")) == TEXT("/Script/UAFAnimNode.UAFAnimNodeDesc"))
						{
							NumChildren++;
						}
					}

					if (NumChildren != 1)
					{
						CachedAllowedStructs.Add(*StructIt);
					}
				}
			}
		}

		return CachedAllowedStructs;
	}

	// The base node types the selector may offer, which is every type a base node is allowed to be: the single-child
	// ones are modifiers, and they are authored through the modifier list instead.
	static TArray<const UScriptStruct*> GetBaseNodeSelectableStructs()
	{
		TArray<const UScriptStruct*> Structs;
		Structs.Reserve(GetBaseNodeAllowedStructs().Num());

		for (const TSoftObjectPtr<const UScriptStruct>& StructPtr : GetBaseNodeAllowedStructs())
		{
			if (const UScriptStruct* Struct = StructPtr.Get())
			{
				Structs.Add(Struct);
			}
		}

		return Structs;
	}

	FUAFAnimNodeDescExDetails::FUAFAnimNodeDescExDetails(const TWeakPtr<UE::Workspace::IWorkspaceEditor>& InWorkspaceEditorWeak)
		: WeakWorkspaceEditor(InWorkspaceEditorWeak)
	{
	}

	void FUAFAnimNodeDescExDetails::CustomizeHeader(TSharedRef<IPropertyHandle> InStructPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
	{
		CachedUtils = StructCustomizationUtils.GetPropertyUtilities();
		DataListHandle = InStructPropertyHandle;

		InStructPropertyHandle->SetOnChildPropertyValueChanged(FSimpleDelegate::CreateRaw(this, &FUAFAnimNodeDescExDetails::OnNodeDataChanged));

		// Filter dropped/selected assets to those that can legally be referenced from the owning asset
		FAssetReferenceFilterContext AssetReferenceFilterContext;
		TArray<UObject*> OuterObjects;
		InStructPropertyHandle->GetOuterObjects(OuterObjects);
		AssetReferenceFilterContext.AddReferencingAssets(OuterObjects);
		AssetReferenceFilter = GEditor ? GEditor->MakeAssetReferenceFilter(AssetReferenceFilterContext) : nullptr;

		// The struct's own header row hosts the base node UI:
		//  - name side: just the FUAFAnimNodeDescEx property name
		//  - value side: the shared node desc selector, which lists registered assets and, under an "Other Nodes"
		//    submenu, the node types that aren't backed by an asset
		// Selecting an asset (or dragging/pasting one onto the row) swaps the node type to match the asset's factory.
		HeaderRow
			.NameContent()
			.HAlign(HAlign_Fill)
			[
				InStructPropertyHandle->CreatePropertyNameWidget()
			]
			.ValueContent()
			.HAlign(HAlign_Fill)
			[
				SNew(SUAFAnimNodeDescSelector)
					.Visibility(this, &FUAFAnimNodeDescExDetails::GetBaseNodeSelectorVisibility)
					.OnGetSelection(this, &FUAFAnimNodeDescExDetails::GetBaseNodeSelection)
					.OnSetAsset(this, &FUAFAnimNodeDescExDetails::SetBaseNodeFromAsset)
					.OnSetStruct(this, &FUAFAnimNodeDescExDetails::OnBaseNodeTypePicked)
					.OnGetNodeTypes_Static(&GetBaseNodeSelectableStructs)
					.OnClear(this, &FUAFAnimNodeDescExDetails::OnClearBaseNode)
					// The base gets no input pose, so a modifier there would wrap nothing. Modifiers go in the list instead
					.AllowModifiers(false)
					.AssetReferenceFilter(AssetReferenceFilter)
					.ThumbnailPool(StructCustomizationUtils.GetThumbnailPool())
					.PropertyHandle(DataListHandle)
					.WorkspaceEditor(WeakWorkspaceEditor)
					.Font(StructCustomizationUtils.GetRegularFont())
			];
	}

	void FUAFAnimNodeDescExDetails::CustomizeChildren(TSharedRef<IPropertyHandle> InStructPropertyHandle, IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
	{
		check(InStructPropertyHandle->IsValidHandle());

		// Instanced structs don't have properties/children so we can't navigate them too well
		// Easier to have an editor only base node and a modifier array
		// From those, we can bake an instanced struct tree on demand
		// Base node should be constrained to those without children (e.g. sequence player)
		// Modifier array should be constrained to nodes with a single child (e.g. scale play rate)

		TSharedPtr<IPropertyHandle> BakedNodeHandle = InStructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFAnimNodeDescEx, BakedNode));
		TSharedPtr<IPropertyHandle> BaseNodeHandle = InStructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFAnimNodeDescEx, BaseNode));
		TSharedPtr<IPropertyHandle> ModifierNodesHandle = InStructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFAnimNodeDescEx, ModifierNodes));

		// The baked result
		StructBuilder.AddProperty(BakedNodeHandle.ToSharedRef());

		// Display Base Node's inner properties as children of this struct (hiding the asset property, which is
		// edited via the header-row asset selector). Base Node type selection is handled in the Header row by a
		// Type selector or Asset Selector.
		{
			TSharedRef<FBaseNodeDataDetails> BaseNodeDataDetails = MakeShared<FBaseNodeDataDetails>(BaseNodeHandle);
			StructBuilder.AddCustomBuilder(BaseNodeDataDetails);
		}

		// Modifiers are also added directly as children of this struct
		{
			ModifierController = MakeShared<FModifierListController>(
				ModifierNodesHandle.ToSharedRef(),
				CachedUtils,
				FSimpleDelegate::CreateSP(this, &FUAFAnimNodeDescExDetails::OnNodeDataChanged));

			const int32 NumModifiers = ModifierController->GetNumModifiers();
			for (int32 Index = 0; Index < NumModifiers; ++Index)
			{
				TSharedRef<FModifierNodeDetails> ModifierDetails = MakeShared<FModifierNodeDetails>(
					ModifierController->GetElementHandle(Index), ModifierController, Index);
				StructBuilder.AddCustomBuilder(ModifierDetails);
			}

			// "Add Modifier" button after the modifier list. Paste Appends pasted modifier
			TWeakPtr<FModifierListController> ControllerWeak = ModifierController;
			StructBuilder.AddCustomRow(LOCTEXT("AddModifier", "Add Modifier"))
				// The row only shows Copy/Paste menu entries when BOTH actions are bound, so bind a disabled Copy
				.CopyAction(FUIAction(
					FExecuteAction::CreateLambda([]() {}),
					FCanExecuteAction::CreateLambda([]() { return false; })))
				.PasteAction(FUIAction(
					FExecuteAction::CreateLambda([ControllerWeak]()
						{
							if (TSharedPtr<FModifierListController> Controller = ControllerWeak.Pin())
							{
								Controller->PasteModifier(INDEX_NONE); // append
							}
						}),
					FCanExecuteAction::CreateLambda([ControllerWeak]()
						{
							TSharedPtr<FModifierListController> Controller = ControllerWeak.Pin();
							return Controller.IsValid() && Controller->CanPasteModifier();
						})))
				.NameContent()
				.HAlign(HAlign_Left)
				[
					ModifierController->MakeAddModifierButton()
				];
		}
	}

	void FUAFAnimNodeDescExDetails::OnNodeDataChanged()
	{
		check(DataListHandle);

		FScopedTransaction ScopedTransaction(LOCTEXT("UAFRefreshNodeData", "Refresh Node Data"));
		DataListHandle->NotifyPreChange();
		DataListHandle->EnumerateRawData([](void* RawData, const int32 DataIndex, const int32 NumDatas)
			{
				FUAFAnimNodeDescEx* DataList = static_cast<FUAFAnimNodeDescEx*>(RawData);

				// The edit may have changed the asset the base node references.
				if (FUAFAnimNodeDesc* BaseNode = DataList->GetBase().GetMutablePtr<FUAFAnimNodeDesc>())
				{
					RefreshParameterBindings(*BaseNode);
				}

				DataList->Refresh();

				return true;
			});
		DataListHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
		DataListHandle->NotifyFinishedChangingProperties();

	}

	void FUAFAnimNodeDescExDetails::SetBaseNodeFromAsset(UObject* Asset)
	{
		check(DataListHandle);

		if (Asset && FUAFAnimNodeDataFactory::IsAssetRegistered(Asset->GetClass()))
		{
			// The base gets no input pose, so the factory refuses an asset that would make a modifier there. A
			// refused asset leaves the base as it was. Each base is made separately, because it keeps the settings of
			// the base it replaces. The bases are made before the transaction, so an asset that every descriptor
			// refuses changes nothing and dirties nothing
			TArray<TInstancedStruct<FUAFAnimNodeDesc>> NewBases;
			bool bAnyRefused = false;
			DataListHandle->EnumerateConstRawData([Asset, &NewBases, &bAnyRefused](const void* RawData, const int32 DataIndex, const int32 NumDatas)
				{
					TInstancedStruct<FUAFAnimNodeDesc>& NewBase = NewBases.AddDefaulted_GetRef();
					if (RawData != nullptr)
					{
						const FUAFAnimNodeDescEx* DataList = static_cast<const FUAFAnimNodeDescEx*>(RawData);
						NewBase = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(Asset, DataList->GetBase(), /*bAllowModifiers*/ false);
						bAnyRefused |= !NewBase.IsValid();
					}
					return true;
				});

			if (bAnyRefused)
			{
				// The base slot that refused the asset above
				FUAFAnimNodeDataFactory::FAssetFilterContext BaseSlot;
				BaseSlot.bAllowModifiers = false;
				FUAFAnimNodeDataFactory::SpawnAssetRefusedNotification(Asset, BaseSlot);
			}

			if (!NewBases.ContainsByPredicate([](const TInstancedStruct<FUAFAnimNodeDesc>& NewBase) { return NewBase.IsValid(); }))
			{
				return;
			}

			FScopedTransaction ScopedTransaction(LOCTEXT("UAFSetBaseNodeFromAsset", "Set Base Node From Asset"));
			DataListHandle->NotifyPreChange();

			DataListHandle->EnumerateRawData([&NewBases](void* RawData, const int32 DataIndex, const int32 NumDatas)
				{
					if (RawData != nullptr && NewBases.IsValidIndex(DataIndex) && NewBases[DataIndex].IsValid())
					{
						static_cast<FUAFAnimNodeDescEx*>(RawData)->SetBase(NewBases[DataIndex]);
					}
					return true;
				});

			DataListHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
			DataListHandle->NotifyFinishedChangingProperties();

			// refresh details panel after changing the base node desc struct
			if (CachedUtils.IsValid())
			{
				CachedUtils->RequestForceRefresh();
			}
		}
	}

	FUAFAnimNodeDescSelection FUAFAnimNodeDescExDetails::GetBaseNodeSelection() const
	{
		FUAFAnimNodeDescSelection Selection;

		if (!DataListHandle.IsValid() || !DataListHandle->IsValidHandle())
		{
			// The handle can be invalid on details rebuilds; an empty selection is still a uniform one, which is what
			// keeps the selector from reading "Multiple Values".
			return Selection;
		}

		const UObject* CommonAsset = nullptr;
		bool bFirst = true;

		DataListHandle->EnumerateConstRawData([&Selection, &CommonAsset, &bFirst](const void* RawData, const int32, const int32)
			{
				const UScriptStruct* ThisStruct = nullptr;
				const UObject* ThisAsset = nullptr;

				if (const FUAFAnimNodeDescEx* DataList = static_cast<const FUAFAnimNodeDescEx*>(RawData))
				{
					ThisStruct = DataList->GetBase().GetScriptStruct();

					if (const FUAFAnimNodeDesc* BaseDesc = DataList->GetBase().GetPtr())
					{
						if (const IUAFAnimNodeDescHasAsset* HasAsset = Cast<IUAFAnimNodeDescHasAsset>(BaseDesc))
						{
							ThisAsset = HasAsset->GetAsset();
						}
					}
				}

				if (bFirst)
				{
					Selection.Struct = ThisStruct;
					CommonAsset = ThisAsset;
					bFirst = false;
				}
				else if (Selection.Struct != ThisStruct || CommonAsset != ThisAsset)
				{
					// The descs disagree, so there is nothing to show but "Multiple Values".
					Selection = FUAFAnimNodeDescSelection();
					Selection.bUniform = false;
					CommonAsset = nullptr;
					return false; // no need to keep enumerating
				}

				return true;
			});

		if (CommonAsset != nullptr)
		{
			Selection.Asset = FAssetData(CommonAsset);
		}

		return Selection;
	}

	EVisibility FUAFAnimNodeDescExDetails::GetBaseNodeSelectorVisibility() const
	{
		if (!DataListHandle.IsValid() || !DataListHandle->IsValidHandle())
		{
			return EVisibility::Visible;
		}

		bool bShowAssetWidget = true;

		DataListHandle->EnumerateConstRawData([&bShowAssetWidget](const void* RawData, const int32, const int32)
			{
				if (const FUAFAnimNodeDescEx* DataList = static_cast<const FUAFAnimNodeDescEx*>(RawData))
				{
					if (const FUAFAnimNodeDesc* BaseDesc = DataList->GetBase().GetPtr())
					{
						if (const IUAFAnimNodeDescHasAsset* HasAsset = Cast<IUAFAnimNodeDescHasAsset>(BaseDesc))
						{
							bShowAssetWidget = HasAsset->ShowAssetWidget();
						}
					}
				}

				return bShowAssetWidget; // stop at the first desc that hides it
			});

		return bShowAssetWidget ? EVisibility::Visible : EVisibility::Collapsed;
	}

	void FUAFAnimNodeDescExDetails::OnClearBaseNode()
	{
		check(DataListHandle);

		FScopedTransaction Transaction(LOCTEXT("UAFClearBaseNode", "Clear Base Node"));
		DataListHandle->NotifyPreChange();
		DataListHandle->EnumerateRawData([](void* RawData, const int32, const int32)
			{
				FUAFAnimNodeDescEx* DataList = static_cast<FUAFAnimNodeDescEx*>(RawData);
				if (DataList != nullptr)
				{
					DataList->ResetBase();
				}
				return true;
			});
		DataListHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
		DataListHandle->NotifyFinishedChangingProperties();

		// The base node type changed (now empty), so rebuild the panel
		if (CachedUtils.IsValid())
		{
			CachedUtils->RequestForceRefresh();
		}
	}

	void FUAFAnimNodeDescExDetails::OnBaseNodeTypePicked(const UScriptStruct* InStruct)
	{
		check(DataListHandle);

		FScopedTransaction Transaction(LOCTEXT("UAFSetBaseNodeType", "Set Base Node Type"));
		DataListHandle->NotifyPreChange();
		DataListHandle->EnumerateRawData([InStruct](void* RawData, const int32, const int32)
			{
				FUAFAnimNodeDescEx* DataList = static_cast<FUAFAnimNodeDescEx*>(RawData);

				// Changing the type discards the previous base node's settings (it's a different struct).
				TInstancedStruct<FUAFAnimNodeDesc> NewBase;
				if (InStruct != nullptr)
				{
					NewBase.InitializeAsScriptStruct(InStruct);
				}
				DataList->SetBase(NewBase);

				return true;
			});
		DataListHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
		DataListHandle->NotifyFinishedChangingProperties();

		// The base node is now a different struct type, so rebuild the panel to show its properties
		if (CachedUtils.IsValid())
		{
			CachedUtils->RequestForceRefresh();
		}
	}

}

#undef LOCTEXT_NAMESPACE
