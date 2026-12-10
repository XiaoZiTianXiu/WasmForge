// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFModifierListController.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IPropertyUtilities.h"
#include "Modules/ModuleManager.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "SInstancedStructPicker.h" // for FInstancedStructFilter
#include "SPositiveActionButton.h"
#include "Styling/SlateIconFinder.h"
#include "Styling/StyleColors.h"
#include "StructUtils/InstancedStruct.h"
#include "StructViewerFilter.h"
#include "StructViewerModule.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UAFModifierListController"

namespace UE::UAF::AnimNodeEditor
{

	// Drag/drop operation used to reorder modifier entries. Carries the source index of the dragged row.
	class FModifierRowDragDropOp : public FDecoratedDragDropOp
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FModifierRowDragDropOp, FDecoratedDragDropOp)

		explicit FModifierRowDragDropOp(int32 InSourceIndex)
			: SourceIndex(InSourceIndex)
		{
		}

		int32 SourceIndex = INDEX_NONE;
	};

	/**
	 * Drag/drop handler for a single modifier row.
	 */
	class FModifierRowDragDropHandler : public IDetailDragDropHandler
	{
	public:
		FModifierRowDragDropHandler(TWeakPtr<FModifierListController> InOwner, int32 InIndex)
			: Owner(InOwner)
			, Index(InIndex)
		{
		}

		virtual TSharedPtr<FDragDropOperation> CreateDragDropOperation() const override;
		virtual TOptional<EItemDropZone> CanAcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone) const override;
		virtual bool AcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone) const override;
		virtual bool UseHandleWidget() const override { return true; }

	private:
		TWeakPtr<FModifierListController> Owner;
		int32 Index = INDEX_NONE;
	};

	TSharedPtr<FDragDropOperation> FModifierRowDragDropHandler::CreateDragDropOperation() const
	{
		TSharedPtr<FModifierListController> Builder = Owner.Pin();
		return Builder.IsValid() ? Builder->CreateReorderDragOp(Index) : nullptr;
	}

	TOptional<EItemDropZone> FModifierRowDragDropHandler::CanAcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone) const
	{
		TSharedPtr<FModifierRowDragDropOp> DragOp = DragDropEvent.GetOperationAs<FModifierRowDragDropOp>();
		TSharedPtr<FModifierListController> Builder = Owner.Pin();
		if (!DragOp.IsValid() || !Builder.IsValid())
		{
			return TOptional<EItemDropZone>();
		}

		// convert OntoItem to BelowItem
		const EItemDropZone TargetZone = (DropZone == EItemDropZone::OntoItem) ? EItemDropZone::BelowItem : DropZone;
		return TargetZone;
	}

	bool FModifierRowDragDropHandler::AcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone) const
	{
		TSharedPtr<FModifierRowDragDropOp> DragOp = DragDropEvent.GetOperationAs<FModifierRowDragDropOp>();
		TSharedPtr<FModifierListController> Builder = Owner.Pin();
		if (!DragOp.IsValid() || !Builder.IsValid())
		{
			return false;
		}

		const EItemDropZone TargetZone = (DropZone == EItemDropZone::OntoItem) ? EItemDropZone::BelowItem : DropZone;
		const int32 NewIndex = Builder->ComputeReorderIndex(DragOp->SourceIndex, Index, TargetZone);
		if (NewIndex == INDEX_NONE)
		{
			return false;
		}

		Builder->MoveModifier(DragOp->SourceIndex, NewIndex);
		return true;
	}

	//////////////////////////////////////////////////////////////////////////
	// FModifierNodeDetails

	FModifierNodeDetails::FModifierNodeDetails(TSharedPtr<IPropertyHandle> InElementHandle, TWeakPtr<FModifierListController> InOwner, int32 InIndex)
		: FInstancedStructDataDetails(InElementHandle)
		, ElementHandle(InElementHandle)
		, Owner(InOwner)
		, Index(InIndex)
	{
	}

	FName FModifierNodeDetails::GetName() const
	{
		// Unique per element so sibling rows don't collide
		return FName("ModifierNode", Index);
	}

	const UScriptStruct* FModifierNodeDetails::GetModifierStruct() const
	{
		const UScriptStruct* CommonStruct = nullptr;
		bool bFirst = true;

		if (ElementHandle.IsValid() && ElementHandle->IsValidHandle())
		{
			ElementHandle->EnumerateConstRawData([&CommonStruct, &bFirst](const void* RawData, const int32, const int32)
				{
					const FInstancedStruct* InstancedStruct = static_cast<const FInstancedStruct*>(RawData);
					const UScriptStruct* StructType = InstancedStruct ? InstancedStruct->GetScriptStruct() : nullptr;
					if (bFirst)
					{
						CommonStruct = StructType;
						bFirst = false;
					}
					else if (CommonStruct != StructType)
					{
						CommonStruct = nullptr;
						return false;
					}
					return true;
				});
		}

		return CommonStruct;
	}

	void FModifierNodeDetails::GenerateHeaderRowContent(FDetailWidgetRow& NodeRow)
	{
		FInstancedStructDataDetails::GenerateHeaderRowContent(NodeRow);

		const UScriptStruct* ModifierStruct = GetModifierStruct();
		const FText DisplayName = ModifierStruct ? ModifierStruct->GetDisplayNameText() : LOCTEXT("InvalidModifier", "(invalid)");
		const FSlateBrush* IconBrush = FSlateIconFinder::FindIconBrushForClass(ModifierStruct, "ClassIcon.Object");

		const int32 RowIndex = Index;
		TWeakPtr<FModifierListController> OwnerWeak = Owner;

		// The row supplies the reorder handle (left) and insertion line itself via this handler
		NodeRow.DragDropHandler(MakeShared<FModifierRowDragDropHandler>(Owner, Index));

		// Right-click context menu Copy/Paste for this modifier
		NodeRow
			.CopyAction(FUIAction(
				FExecuteAction::CreateLambda([OwnerWeak, RowIndex]()
					{
						if (TSharedPtr<FModifierListController> Builder = OwnerWeak.Pin())
						{
							Builder->CopyModifier(RowIndex);
						}
					})))
			.PasteAction(FUIAction(
				FExecuteAction::CreateLambda([OwnerWeak, RowIndex]()
					{
						if (TSharedPtr<FModifierListController> Builder = OwnerWeak.Pin())
						{
							Builder->PasteModifier(RowIndex);
						}
					}),
				FCanExecuteAction::CreateLambda([OwnerWeak]()
					{
						TSharedPtr<FModifierListController> Builder = OwnerWeak.Pin();
						return Builder.IsValid() && Builder->CanPasteModifier();
					})));

		NodeRow
			.NameContent()
			.HAlign(HAlign_Fill)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					// Icon for Modifier Node Struct 
					SNew(SImage)
						.Image(IconBrush)
				]
				+ SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				[
					// Modifier Node Name
					SNew(STextBlock)
						.Text(DisplayName)
						.Font(IDetailLayoutBuilder::GetDetailFont())
				]
			]
			.ExtensionContent()
			[
				// Delete button
				PropertyCustomizationHelpers::MakeDeleteButton(
					FSimpleDelegate::CreateLambda([OwnerWeak, RowIndex]()
						{
							if (TSharedPtr<FModifierListController> Builder = OwnerWeak.Pin())
							{
								Builder->OnDeleteModifier(RowIndex);
							}
						}),
					LOCTEXT("DeleteModifierTooltip", "Remove this modifier"))
			];
	}

	//////////////////////////////////////////////////////////////////////////
	// FModifierListController

	FModifierListController::FModifierListController(TSharedRef<IPropertyHandle> InArrayHandle, TSharedPtr<IPropertyUtilities> InPropUtils, FSimpleDelegate InOnModifiersChanged)
		: ArrayHandle(InArrayHandle)
		, ArrayInterface(InArrayHandle->AsArray())
		, PropUtils(InPropUtils)
		, OnModifiersChanged(InOnModifiersChanged)
	{
		check(ArrayInterface.IsValid());
	}

	int32 FModifierListController::GetNumModifiers() const
	{
		uint32 NumElements = 0;
		ArrayInterface->GetNumElements(NumElements);
		return static_cast<int32>(NumElements);
	}

	TSharedPtr<IPropertyHandle> FModifierListController::GetElementHandle(int32 Index) const
	{
		return ArrayHandle->GetChildHandle(Index);
	}

	TSharedRef<SWidget> FModifierListController::MakeAddModifierButton()
	{
		return SNew(SPositiveActionButton)
			.Text(LOCTEXT("AddModifier", "Add Modifier"))
			.OnGetMenuContent(this, &FModifierListController::GenerateAddModifierMenu);
	}

	TSharedPtr<FDragDropOperation> FModifierListController::CreateReorderDragOp(int32 Index) const
	{
		const UScriptStruct* ModifierStruct = nullptr;
		if (TSharedPtr<IPropertyHandle> ElementHandle = ArrayHandle->GetChildHandle(Index))
		{
			ElementHandle->EnumerateConstRawData([&ModifierStruct](const void* RawData, const int32, const int32)
				{
					const FInstancedStruct* InstancedStruct = static_cast<const FInstancedStruct*>(RawData);
					ModifierStruct = InstancedStruct ? InstancedStruct->GetScriptStruct() : nullptr;
					return false;
				});
		}

		TSharedRef<FModifierRowDragDropOp> DragOp = MakeShared<FModifierRowDragDropOp>(Index);
		DragOp->CurrentHoverText = ModifierStruct ? ModifierStruct->GetDisplayNameText() : LOCTEXT("DragModifier", "Modifier");
		DragOp->CurrentIconBrush = FSlateIconFinder::FindIconBrushForClass(ModifierStruct, "ClassIcon.Object");
		DragOp->SetupDefaults();
		DragOp->Construct();

		return DragOp;
	}

	int32 FModifierListController::ComputeReorderIndex(int32 SourceIndex, int32 TargetIndex, EItemDropZone DropZone) const
	{
		if (SourceIndex == INDEX_NONE || DropZone == EItemDropZone::OntoItem)
		{
			return INDEX_NONE;
		}

		int32 NewIndex = TargetIndex;
		if (DropZone == EItemDropZone::BelowItem)
		{
			++NewIndex;
		}
		if (SourceIndex < NewIndex)
		{
			// Removing the source first shifts everything after it up by one
			--NewIndex;
		}

		return (NewIndex == SourceIndex || NewIndex < 0) ? INDEX_NONE : NewIndex;
	}

	void FModifierListController::MoveModifier(int32 SourceIndex, int32 NewIndex)
	{
		FScopedTransaction Transaction(LOCTEXT("ReorderModifierTransaction", "Reorder Modifier"));
		ArrayInterface->MoveElementTo(SourceIndex, NewIndex);
		OnModifiersChanged.ExecuteIfBound();

		if (PropUtils.IsValid())
		{
			PropUtils->RequestForceRefresh();
		}
	}

	void FModifierListController::OnDeleteModifier(int32 Index)
	{
		FScopedTransaction Transaction(LOCTEXT("DeleteModifierTransaction", "Delete Modifier"));
		ArrayInterface->DeleteItem(Index);
		OnModifiersChanged.ExecuteIfBound();

		// Rows are built in CustomizeChildren, so rebuild the panel to reflect the removed entry
		if (PropUtils.IsValid())
		{
			PropUtils->RequestForceRefresh();
		}
	}

	void FModifierListController::CopyModifier(int32 Index) const
	{
		if (TSharedPtr<IPropertyHandle> ElementHandle = ArrayHandle->GetChildHandle(Index))
		{
			FString Value;
			if (ElementHandle->GetValueAsFormattedString(Value, PPF_Copy) == FPropertyAccess::Success)
			{
				FPlatformApplicationMisc::ClipboardCopy(*Value);
			}
		}
	}

	const UScriptStruct* FModifierListController::GetClipboardModifierStruct() const
	{
		FString ClipboardText;
		FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
		if (ClipboardText.IsEmpty())
		{
			return nullptr;
		}

		FInstancedStruct TempValue;
		const TCHAR* Buffer = *ClipboardText;
		if (!TempValue.ImportTextItem(Buffer, PPF_Copy, nullptr, nullptr))
		{
			return nullptr;
		}

		const UScriptStruct* StructType = TempValue.GetScriptStruct();
		return (StructType != nullptr && StructType->IsChildOf(FUAFModifierAnimNodeDesc::StaticStruct())) ? StructType : nullptr;
	}

	const UScriptStruct* FModifierListController::GetModifierStructAt(int32 Index) const
	{
		const UScriptStruct* ModifierStruct = nullptr;
		if (TSharedPtr<IPropertyHandle> ElementHandle = ArrayHandle->GetChildHandle(Index))
		{
			ElementHandle->EnumerateConstRawData([&ModifierStruct](const void* RawData, const int32, const int32)
				{
					const FInstancedStruct* InstancedStruct = static_cast<const FInstancedStruct*>(RawData);
					ModifierStruct = InstancedStruct ? InstancedStruct->GetScriptStruct() : nullptr;
					return false;
				});
		}
		return ModifierStruct;
	}

	bool FModifierListController::CanPasteModifier() const
	{
		return GetClipboardModifierStruct() != nullptr;
	}

	void FModifierListController::PasteModifier(int32 Index)
	{
		const UScriptStruct* PastedStruct = GetClipboardModifierStruct();
		if (PastedStruct == nullptr)
		{
			return;
		}

		FString ClipboardText;
		FPlatformApplicationMisc::ClipboardPaste(ClipboardText);

		const int32 NumModifiers = GetNumModifiers();

		// Replace in-place when the clicked modifier is the same type as the clipboard's,
		// otherwise insert a new modifier at the clicked position, or append, if Index is not valid
		const bool bAppend = (Index < 0 || Index >= NumModifiers);
		const bool bReplaceInPlace = !bAppend && (GetModifierStructAt(Index) == PastedStruct);

		FScopedTransaction Transaction(LOCTEXT("PasteModifierTransaction", "Paste Modifier"));

		int32 TargetIndex = Index;
		if (bAppend)
		{
			ArrayInterface->AddItem();
			TargetIndex = GetNumModifiers() - 1;
		}
		else if (!bReplaceInPlace)
		{
			ArrayInterface->Insert(Index);
			TargetIndex = Index;
		}

		if (TSharedPtr<IPropertyHandle> ElementHandle = ArrayHandle->GetChildHandle(TargetIndex))
		{
			ElementHandle->SetValueFromFormattedString(ClipboardText, EPropertyValueSetFlags::DefaultFlags);
		}

		OnModifiersChanged.ExecuteIfBound();

		// The modifier list/types changed, so rebuild the panel to show the pasted modifier's properties
		if (PropUtils.IsValid())
		{
			PropUtils->RequestForceRefresh();
		}
	}

	TSharedRef<SWidget> FModifierListController::GenerateAddModifierMenu()
	{
		TSharedRef<FInstancedStructFilter> StructFilter = MakeShared<FInstancedStructFilter>();
		StructFilter->BaseStruct = FUAFModifierAnimNodeDesc::StaticStruct();
		StructFilter->bAllowUserDefinedStructs = false;
		StructFilter->bAllowBaseStruct = false; // can't add the abstract base
		StructFilter->bAllowChildStructs = true;

		if (GEditor)
		{
			FAssetReferenceFilterContext AssetReferenceFilterContext;
			TArray<UObject*> OuterObjects;
			ArrayHandle->GetOuterObjects(OuterObjects);
			AssetReferenceFilterContext.AddReferencingAssets(OuterObjects);
			StructFilter->AssetReferenceFilter = GEditor->MakeAssetReferenceFilter(AssetReferenceFilterContext);
		}

		FStructViewerInitializationOptions Options;
		Options.bShowNoneOption = false;
		Options.StructFilter = StructFilter;
		Options.NameTypeToDisplay = EStructViewerNameTypeToDisplay::DisplayName;
		Options.DisplayMode = EStructViewerDisplayMode::ListView;
		Options.bAllowViewOptions = false;

		FOnStructPicked OnPicked = FOnStructPicked::CreateSP(this, &FModifierListController::OnAddModifierPicked);

		return SNew(SBox)
			.WidthOverride(280.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.MaxHeight(500.0f)
				[
					FModuleManager::LoadModuleChecked<FStructViewerModule>("StructViewer").CreateStructViewer(Options, OnPicked)
				]
			];
	}

	void FModifierListController::OnAddModifierPicked(const UScriptStruct* InStruct)
	{
		FSlateApplication::Get().DismissAllMenus();

		if (InStruct == nullptr)
		{
			return;
		}

		FScopedTransaction Transaction(LOCTEXT("AddModifierTransaction", "Add Modifier"));

		ArrayHandle->NotifyPreChange();

		// Append a new element and initialize its instanced struct to the picked type
		ArrayHandle->EnumerateRawData([InStruct](void* RawData, const int32 /*DataIndex*/, const int32 /*NumDatas*/)
			{
				TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>* ModifierArray = static_cast<TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>*>(RawData);
				ModifierArray->AddDefaulted_GetRef().InitializeAsScriptStruct(InStruct);
				return true;
			});

		ArrayHandle->NotifyPostChange(EPropertyChangeType::ArrayAdd);
		ArrayHandle->NotifyFinishedChangingProperties();

		OnModifiersChanged.ExecuteIfBound();

		if (PropUtils.IsValid())
		{
			PropUtils->RequestForceRefresh();
		}
	}
}

#undef LOCTEXT_NAMESPACE
