// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SModularRigHierarchyTreeItem.h"

#include "ControlRigEditorStyle.h"
#include "Editor/Hierarchy/DragDrop/ModularRigHierarchyArrayElementDragDropOp.h"
#include "Editor/Hierarchy/Models/ModularRigHierarchyElementWarning.h"
#include "Editor/Hierarchy/Models/ModularRigHierarchyViewModel.h"
#include "ModularRigController.h"
#include "Editor/Hierarchy/Widgets/SModularRigHierarchyTreeView.h"
#include "Editor/SRigConnectorTargetWidget.h"
#include "Framework/Application/MenuStack.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "PropertyCustomizationHelpers.h"
#include "Rigs/RigHierarchyController.h"
#include "RigVMCore/RigVM.h"
#include "RigVMCore/RigVMVariant.h"
#include "RigVMEditorAsset.h"
#include "ScopedTransaction.h"
#include "Styling/StyleColors.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"

#define LOCTEXT_NAMESPACE "SModularRigHierarchyTreeItem"

void SModularRigHierarchyTreeItem::Construct(
	const FArguments& InArgs,
	const TSharedRef<STableViewBase>& OwnerTable, 
	const TSharedRef<FModularRigHierarchyTreeElement>& InRigTreeElement, 
	const TSharedPtr<SModularRigHierarchyTreeView>& InTreeView, 
	bool bPinned)
{
	WeakTreeView = InTreeView;
	WeakRigTreeElement = InRigTreeElement;

	if (InRigTreeElement->GetKey().IsEmpty())
	{
		SMultiColumnTableRow<TSharedPtr<FModularRigHierarchyTreeElement>>::Construct(
			SMultiColumnTableRow<TSharedPtr<FModularRigHierarchyTreeElement>>::FArguments()
			.ShowSelection(false)
			.OnCanAcceptDrop(FOnModularRigTreeCanAcceptDrop::CreateSP(InTreeView.Get(), &SModularRigHierarchyTreeView::OnCanAcceptDrop))
			.OnAcceptDrop(FOnModularRigTreeAcceptDrop::CreateSP(InTreeView.Get(), &SModularRigHierarchyTreeView::OnAcceptDrop))
			, OwnerTable);

		return;
	}

	const FString& ModuleName = InRigTreeElement->GetModuleName().ToString();
	const FRigHierarchyModulePath ConnectorModulePath(ModuleName, InRigTreeElement->GetConnectorName());
	ConnectorKey = FRigElementKey(ConnectorModulePath.GetPathFName(), ERigElementType::Connector);

	// Array entry rows are not selectable; they are reordered via their drag handle (see OnMouseButtonDown).
	const bool bIsArrayElement = InRigTreeElement->IsArrayElement();

	SMultiColumnTableRow<TSharedPtr<FModularRigHierarchyTreeElement>>::Construct(
		SMultiColumnTableRow<TSharedPtr<FModularRigHierarchyTreeElement>>::FArguments()
		.OnDragDetected(FOnDragDetected::CreateSP(InTreeView.Get(), &SModularRigHierarchyTreeView::OnDragDetected))
		.OnCanAcceptDrop(FOnModularRigTreeCanAcceptDrop::CreateSP(InTreeView.Get(), &SModularRigHierarchyTreeView::OnCanAcceptDrop))
		.OnAcceptDrop(FOnModularRigTreeAcceptDrop::CreateSP(InTreeView.Get(), &SModularRigHierarchyTreeView::OnAcceptDrop))
		.ShowSelection(!bIsArrayElement)
		.ShowWires(true),
		OwnerTable);
}

void SModularRigHierarchyTreeItem::OnNameCommitted(const FText& InText, ETextCommit::Type InCommitType) const
{
	// for now only allow enter
	// because it is important to keep the unique names per pose
	if (WeakRigTreeElement.IsValid() &&
		InCommitType == ETextCommit::OnEnter)
	{
		const FScopedTransaction RenameModuleTransaction(LOCTEXT("RenameModuleTransaction", "Rename Module"));

		WeakRigTreeElement.Pin()->SetModuleName(InText);
	}
}

bool SModularRigHierarchyTreeItem::OnVerifyNameChanged(const FText& InText, FText& OutErrorMessage)
{
	if (WeakRigTreeElement.IsValid())
	{
		return WeakRigTreeElement.Pin()->VerifyModuleName(InText, OutErrorMessage);
	}
	
	return false;
}

FReply SModularRigHierarchyTreeItem::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const TSharedPtr<SModularRigHierarchyTreeView> TreeView = WeakTreeView.Pin();
	const TSharedPtr<FModularRigHierarchyTreeElement> Element = WeakRigTreeElement.Pin();

	// Array elements can only be dragged with their rearrange handle
	if (Element.IsValid() &&
		Element->IsArrayElement())
	{
		return FReply::Handled();
	}

	// SMultiColumnTableRow doesn't support the bAllowPreselectedItemActivation slate arg,
	// hence handle reselecting selected elements here
	if (TreeView.IsValid() &&
		Element.IsValid() &&
		MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton &&
		!MouseEvent.GetModifierKeys().AnyModifiersDown() &&
		IsSelected())
	{
		TreeView->ClearSelection();
		TreeView->SetItemSelection(Element, true, ESelectInfo::OnMouseClick);

		return FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton);
	}

	return Super::OnMouseButtonDown(MyGeometry, MouseEvent);
}

FReply SModularRigHierarchyTreeItem::OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// For array items, test if the user drags the rearrange handle and only allow to drag from there
	const TSharedPtr<FModularRigHierarchyTreeElement> Element = WeakRigTreeElement.Pin();
	if (Element.IsValid() &&
		Element->IsArrayElement())
	{
		// Carry the display-row ordinal so the drop handler can reorder this entry whether it is a
		// resolved target row or an empty (pending) row.
		const TSharedRef<FModularRigHierarchyArrayElementDragDropOp> DragDropOp =
			FModularRigHierarchyArrayElementDragDropOp::New(
				Element->GetModuleName(),
				Element->GetConnectorName(),
				Element->GetArrayIndex());

		return FReply::Handled().BeginDragDrop(DragDropOp);
	}

	return Super::OnDragDetected(MyGeometry, MouseEvent);
}

FReply SModularRigHierarchyTreeItem::OnReorderHandleMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// Array reordering occurs here
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		return FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton);
	}

	return FReply::Unhandled();
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::GenerateWidgetForColumn(const FName& ColumnName)
{
	const TSharedPtr<FModularRigHierarchyTreeElement> Element = WeakRigTreeElement.Pin();
	const bool bIsArrayElement = Element.IsValid() && Element->IsArrayElement();

	// Connector and array rows borrow their module's name, so they would repeat its state per row.
	const bool bIsModuleRow = Element.IsValid() && Element->IsPrimary() && !Element->GetKey().IsEmpty();

	TSharedRef<SWidget> ColumnWidget = SNullWidget::NullWidget;
	if (ColumnName == SModularRigHierarchyTreeView::Column_ModuleName)
	{
		// An array-connector entry row shows a compact "[N]" index label instead of the module name/icon.
		ColumnWidget = bIsArrayElement ? CreateArrayElementLabelWidget() : CreateModuleNameWidget();
	}
	else if (ColumnName == SModularRigHierarchyTreeView::Column_Warnings)
	{
		ColumnWidget = bIsArrayElement ? SNullWidget::NullWidget : CreateWarningsWidget();
	}
	else if (ColumnName == SModularRigHierarchyTreeView::Column_Nativized)
	{
		ColumnWidget = bIsModuleRow ? CreateNativizedWidget() : SNullWidget::NullWidget;
	}
	else if (ColumnName == SModularRigHierarchyTreeView::Column_Connector)
	{
		ColumnWidget = CreateConnectorWidget();
	}
	else if (ColumnName == SModularRigHierarchyTreeView::Column_ModuleClass)
	{
		ColumnWidget = bIsArrayElement ? SNullWidget::NullWidget : CreateModuleClassWidget();
	}
	else if (ColumnName == SModularRigHierarchyTreeView::Column_ModuleTags)
	{
		ColumnWidget = bIsArrayElement ? SNullWidget::NullWidget : CreateModuleTagsWidget();
	}
	else
	{
		ensureMsgf(false, TEXT("Unhandled column name, creating null widget for Column %s"), *ColumnName.ToString());
	}

	// The trailing spacer row (empty key) keeps its natural size.
	if (!Element.IsValid() || Element->GetKey().IsEmpty())
	{
		return ColumnWidget;
	}

	// Force a common height, STreeView does not support variable height rows
	constexpr float RowHeight = 30.f;
	return SNew(SBox)
		.HeightOverride(RowHeight)
		[
			ColumnWidget
		];
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateModuleNameWidget()
{
	constexpr float TopPadding = 2.f;
		
	TSharedPtr<SInlineEditableTextBlock> InlineWidget;
		
	const TSharedRef<SWidget> Widget = 
		SNew(SHorizontalBox)
		.ToolTipText(GetModuleNameTooltip())

		+SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(6, 0.f, 0, 0)
		.VAlign(VAlign_Fill)
		[
			SNew(SExpanderArrow, SharedThis(this))
			.IndentAmount(12)
			.ShouldDrawWires(true)
		]

		+SHorizontalBox::Slot()
		.MaxWidth(25)
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Center)
		.Padding(FMargin(0.f, TopPadding, 3.f, 0.f))
		[
			SNew(SVerticalBox)
			+SVerticalBox::Slot()
			.MaxHeight(25)
			[
				SNew(SImage)
				.Image_Lambda([this]() -> const FSlateBrush*
				{
					if (WeakRigTreeElement.IsValid())
					{
						return WeakRigTreeElement.Pin()->GetIconBrush();
					}

					return nullptr;
				})
				.ColorAndOpacity_Lambda([this]()
				{
					if (WeakRigTreeElement.IsValid())
					{
						return WeakRigTreeElement.Pin()->GetIconColor();
					}

					return FSlateColor::UseForeground();
				})
				.DesiredSizeOverride(FVector2D(16.0, 16.0))
			]
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0, TopPadding, 0, 0)
		[
			SAssignNew(InlineWidget, SInlineEditableTextBlock)
			.Text(this, &SModularRigHierarchyTreeItem::GetModuleName, true)
			.MaximumLength(NAME_SIZE-1)
			.OnVerifyTextChanged(this, &SModularRigHierarchyTreeItem::OnVerifyNameChanged)
			.OnTextCommitted(this, &SModularRigHierarchyTreeItem::OnNameCommitted)
			.MultiLine(false)
			.Font(FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont"))
			.ColorAndOpacity_Lambda([this]()
			{
				if(WeakRigTreeElement.IsValid())
				{
					return WeakRigTreeElement.Pin()->GetTextColor();
				}
				return FSlateColor::UseForeground();
			})
		];

	if (WeakRigTreeElement.IsValid())
	{
		WeakRigTreeElement.Pin()->OnRenameRequested.BindSP(InlineWidget.Get(), &SInlineEditableTextBlock::EnterEditingMode);
	}

	return Widget;
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateWarningsWidget()
{
	using namespace UE::ControlRigEditor;

	const TSharedRef<SWidget> Widget = SNew(SBorder)
		.BorderImage(FAppStyle::Get().GetBrush("NoBorder"))
		.Padding(0.f)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SImage)
			.ToolTipText(GetModuleNameTooltip())
			.Visibility_Lambda([this]()
			{
				return GetWarning().IsValid() ? EVisibility::Visible : EVisibility::Hidden;
			})
			.ToolTipText_Lambda([this]()
			{
				const TSharedPtr<FModularRigHierarchyElementWarning> Warning = GetWarning();
				return Warning.IsValid() ? Warning->GetTooltip() : FText::GetEmpty();
			})
			.Image_Lambda([this]()
			{
				const TSharedPtr<FModularRigHierarchyElementWarning> Warning = GetWarning();
				return Warning.IsValid() ? Warning->GetBrush() : nullptr;
			})
			.DesiredSizeOverride(FVector2D(16, 16))
		];

	return Widget;
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateNativizedWidget()
{
	// Tinted rather than hidden when interpreted, so the cell keeps a tooltip either way.
	const TSharedRef<SWidget> Widget = SNew(SBorder)
		.BorderImage(FAppStyle::Get().GetBrush("NoBorder"))
		.Padding(0.f)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SImage)
			.Image(FAppStyle::Get().GetBrush("Icons.Event"))
			.ColorAndOpacity(this, &SModularRigHierarchyTreeItem::GetNativizedIconColor)
			.ToolTipText(this, &SModularRigHierarchyTreeItem::GetNativizedTooltip)
			.DesiredSizeOverride(FVector2D(16, 16))
		];

	return Widget;
}

FSlateColor SModularRigHierarchyTreeItem::GetNativizedIconColor() const
{
	if (!GetModuleRig())
	{
		return FLinearColor::Transparent;
	}

	return IsModuleNativized() ? FStyleColors::AccentYellow : FStyleColors::White25;
}

FText SModularRigHierarchyTreeItem::GetNativizedTooltip() const
{
	if (!GetModuleRig())
	{
		return FText::GetEmpty();
	}

	return IsModuleNativized() ?
		LOCTEXT("NativizedModuleTooltip", "This module runs nativized C++.") :
		LOCTEXT("InterpretedModuleTooltip", "This module runs the bytecode VM.");
}

bool SModularRigHierarchyTreeItem::IsModuleNativized() const
{
	int32 NativizedCount = 0;
	int32 TotalCount = 0;
	if (const UControlRig* ModuleRig = GetModuleRig())
	{
		// Not GetVM(), which constructs one on demand - this runs per frame from a Slate attribute.
		ModuleRig->GetNativizedExecutionStatus(NativizedCount, TotalCount);
	}

	return NativizedCount > 0;
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateConnectorWidget()
{
	if (const TSharedPtr<FModularRigHierarchyTreeElement> Element = WeakRigTreeElement.Pin())
	{
		// Each entry of an array connector is edited on its own nested row.
		if (Element->IsArrayElement())
		{
			return CreateArrayElementConnectorWidget(Element->GetArrayIndex());
		}
	}

	// An array connector's own row hosts the array-level controls; its targets live on child rows.
	if (IsArrayConnector())
	{
		return CreateArrayConnectorHeaderWidget();
	}

	return CreateSingleConnectorWidget();
}

bool SModularRigHierarchyTreeItem::IsArrayConnector() const
{
	const UModularRig* ModularRig = GetModularRig();
	const URigHierarchy* Hierarchy = ModularRig ? ModularRig->GetHierarchy() : nullptr;
	const FRigConnectorElement* ConnectorElement = Hierarchy ? Hierarchy->Find<FRigConnectorElement>(ConnectorKey) : nullptr;
	return ConnectorElement && ConnectorElement->IsArrayConnector();
}

FRigHierarchyTreeDelegates SModularRigHierarchyTreeItem::MakeConnectorTreeDelegates()
{
	FRigHierarchyTreeDelegates RigTreeDelegates;
	RigTreeDelegates.OnGetHierarchy = FOnGetRigTreeHierarchy::CreateLambda(
		[WeakThis = AsWeak(), this]() -> const URigHierarchy*
		{
			if (WeakThis.IsValid())
			{
				const UModularRig* ModularRig = GetModularRig();
				if (ModularRig)
				{
					return ModularRig->GetHierarchy();
				}
			}

			return nullptr;
		});
	return RigTreeDelegates;
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateSingleConnectorWidget()
{
	const TSharedRef<SWidget> Widget =
		SNew(SHorizontalBox)
		.ToolTipText(GetModuleNameTooltip())

		// Connector
		+ SHorizontalBox::Slot()
		.FillContentWidth(0.f, 1.f)
		.Padding(2.f, 0.f, 0.f, 0.f)
		[
			SNew(SRigConnectorTargetWidget)
			.Clipping(EWidgetClipping::ClipToBoundsAlways)
			.ToolTipText(GetModuleNameTooltip())
			.Outer(const_cast<UModularRig*>(GetModularRig()))
			.ConnectorKey(ConnectorKey)
			.IsArray(false)
			.Targets(GetTargetKeys())
			.OnSetTargetArray(FRigConnectorTargetWidget_SetTargetArray::CreateLambda([this](TArray<FRigElementKey> InTargets)
			{
				if (const TSharedPtr<SModularRigHierarchyTreeView> TreeView = WeakTreeView.Pin())
				{
					TreeView->ResolveConnectorTargets(ConnectorKey, InTargets);
				}
				return false;
			}))
			.RigTreeDelegates(MakeConnectorTreeDelegates())
		]

		// Reset / Use Selected / Select in hierarchy buttons
		+ SHorizontalBox::Slot()
		.Padding(4.f, 0.f)
		.FillContentWidth(1.f, 0.f)
		.HAlign(HAlign_Right)
		[
			CreateConnectorActionButtons()
		];

	return Widget;
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateArrayConnectorHeaderWidget()
{
	const TSharedRef<SWidget> Widget =
		SNew(SHorizontalBox)
		.ToolTipText(GetModuleNameTooltip())

		// Number of entries in the array connector's target list
		+ SHorizontalBox::Slot()
		.FillContentWidth(0.f, 1.f)
		.VAlign(VAlign_Center)
		.Padding(2.f, 0.f, 0.f, 0.f)
		[
			SNew(SBox)
			.MinDesiredWidth(120.f)
			[
				SNew(STextBlock)
				.Font(FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text_Lambda([this]()
				{
					const int32 NumElements = GetTargetKeys().Num();
					return FText::Format(LOCTEXT("ArrayConnectorItemCount", "{0} array {0}|plural(one=element,other=elements)"), NumElements);
				})
			]
		]

		// Add new array entry button
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f, 0.f, 0.f)
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.ButtonStyle(FAppStyle::Get(), "NoBorder")
			.ContentPadding(1.f)
			.ToolTipText(NSLOCTEXT("ControlRigModuleDetails", "Add_Target", "Add Target"))			
			.OnClicked_Lambda([this]()
			{
				// Add a UI-only empty entry row for this connector; the user picks a target on it to commit.
				if (const TSharedPtr<SModularRigHierarchyTreeView> TreeView = WeakTreeView.Pin())
				{
					TreeView->AddPendingArrayConnectorRow(ConnectorKey);
				}
				return FReply::Handled();
			})
			[
				SNew(SImage)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Image(FAppStyle::GetBrush("Icons.PlusCircle"))
			]
		]

		// Clear array button
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f, 0.f, 0.f)
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.ButtonStyle(FAppStyle::Get(), "NoBorder")
			.ContentPadding(1.f)
			.ToolTipText(NSLOCTEXT("ControlRigModuleDetails", "Clear_Targets", "Clear all targets"))
			.IsEnabled_Lambda([this]()
			{
				// Nothing to clear unless the connector holds a committed target or an empty (pending) row.
				const TSharedPtr<SModularRigHierarchyTreeView> TreeView = WeakTreeView.Pin();
				const bool bHasPendingRows = TreeView.IsValid() &&
					TreeView->GetPendingArrayConnectorRowCount(ConnectorKey) > 0;
				return !GetTargetKeys().IsEmpty() || bHasPendingRows;
			})
			.OnClicked_Lambda([this]()
			{
				if (const TSharedPtr<SModularRigHierarchyTreeView> TreeView = WeakTreeView.Pin())
				{
					TreeView->ClearArrayConnector(ConnectorKey);
				}
				return FReply::Handled();
			})
			[
				SNew(SImage)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Image(FAppStyle::GetBrush("Icons.Delete"))
			]
		]

		// Reset / Use Selected / Select in hierarchy buttons
		+ SHorizontalBox::Slot()
		.Padding(4.f, 0.f)
		.FillContentWidth(1.f, 0.f)
		.HAlign(HAlign_Right)
		[
			CreateConnectorActionButtons()
		];

	return Widget;
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateArrayElementConnectorWidget(const int32 InDisplayIndex)
{
	const TSharedPtr<SModularRigHierarchyTreeView> TreeView = WeakTreeView.Pin();
	const bool bIsPending = TreeView.IsValid() && TreeView->IsPendingArrayConnectorRow(ConnectorKey, InDisplayIndex);
	const int32 TargetIndex = TreeView.IsValid() ? 
		TreeView->GetArrayConnectorRowTargetIndex(ConnectorKey, InDisplayIndex) :
		InDisplayIndex;

	TArray<FRigElementKey> InitialTargets;
	if (!bIsPending)
	{
		InitialTargets.Add(GetArrayElementTargetKey(TargetIndex));
	}

	// Duplicate copies this row's committed target, so it only applies to a resolved row; leaving the delegate
	// unbound on an empty row makes MakeInsertDeleteDuplicateButton omit that menu entry.
	FExecuteAction InsertAction = FExecuteAction::CreateLambda([this, InDisplayIndex]()
	{
		if (const TSharedPtr<SModularRigHierarchyTreeView> TreeView = WeakTreeView.Pin())
		{
			TreeView->InsertArrayConnectorTarget(ConnectorKey, InDisplayIndex);
		}
	});
	FExecuteAction DeleteAction = FExecuteAction::CreateLambda([this, InDisplayIndex]()
	{
		if (const TSharedPtr<SModularRigHierarchyTreeView> TreeView = WeakTreeView.Pin())
		{
			TreeView->RemoveArrayConnectorTarget(ConnectorKey, InDisplayIndex);
		}
	});
	FExecuteAction DuplicateAction;
	if (!bIsPending)
	{
		DuplicateAction = FExecuteAction::CreateLambda([this, InDisplayIndex]()
		{
			if (const TSharedPtr<SModularRigHierarchyTreeView> TreeView = WeakTreeView.Pin())
			{
				TreeView->DuplicateArrayConnectorTarget(ConnectorKey, InDisplayIndex);
			}
		});
	}

	// Reuse the single-connector widget (IsArray=false) so the picker applies the same connector
	// rule-based target filtering as a normal connector, and renders unset when given no target.
	const TSharedRef<SHorizontalBox> Widget =
		SNew(SHorizontalBox)
		.ToolTipText(GetModuleNameTooltip())

		+ SHorizontalBox::Slot()
		.FillContentWidth(0.f, 1.f)
		.VAlign(VAlign_Center)
		.Padding(2.f, 0.f, 0.f, 0.f)
		[
			SNew(SRigConnectorTargetWidget)
			.Clipping(EWidgetClipping::ClipToBoundsAlways)
			.Outer(const_cast<UModularRig*>(GetModularRig()))
			.ConnectorKey(ConnectorKey)
			.IsArray(false)
			.Targets(InitialTargets)
			.OnSetTargetArray(FRigConnectorTargetWidget_SetTargetArray::CreateLambda([this, InDisplayIndex](TArray<FRigElementKey> InTargets)
			{
				// The single-connector picker reports its choice as a one-element array.
				const FRigElementKey NewTarget = InTargets.Num() > 0 ? InTargets[0] : FRigElementKey();
				const TSharedPtr<SModularRigHierarchyTreeView> TreeView = WeakTreeView.Pin();
				return TreeView.IsValid() && TreeView->SetArrayConnectorTarget(ConnectorKey, InDisplayIndex, NewTarget);
			}))
			.RigTreeDelegates(MakeConnectorTreeDelegates())
		]

		// Per-entry Insert / Delete / Duplicate menu, matching the property editor's array-element dropdown.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.HAlign(HAlign_Right)
		.Padding(4.f, 0.f)
		[
			PropertyCustomizationHelpers::MakeInsertDeleteDuplicateButton(InsertAction, DeleteAction, DuplicateAction)
		];

	// Reset-to-default: only a resolved row has a committed target to clear, so a pending row shows no reset
	// button. Clearing leaves an empty (pending) row in place at the same ordinal for the user to re-pick.
	if (!bIsPending)
	{
		Widget->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.HAlign(HAlign_Right)
		.Padding(4.f, 0.f)
		[
			PropertyCustomizationHelpers::MakeResetButton(
				FSimpleDelegate::CreateLambda([this, InDisplayIndex]()
				{
					if (const TSharedPtr<SModularRigHierarchyTreeView> TreeView = WeakTreeView.Pin())
					{
						TreeView->ClearArrayConnectorTarget(ConnectorKey, InDisplayIndex);
					}
				}),
				NSLOCTEXT("ControlRigModuleDetails", "Reset_ArrayConnectorTarget", "Reset to default"))
		];
	}

	return Widget;
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateArrayElementLabelWidget()
{
	constexpr float TopPadding = 2.f;

	return
		SNew(SHorizontalBox)
		.ToolTipText(GetModuleNameTooltip())

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(6, 0.f, 0.f, 0.f)
		.VAlign(VAlign_Fill)
		[
			SNew(SExpanderArrow, SharedThis(this))
			.IndentAmount(12)
			.ShouldDrawWires(true)
		]

		// Reorder handle: dragging it moves this entry within the array (rows are not selectable).
		// Shown on every entry row, including empty (pending) ones, so an unresolved row can be reordered too.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, TopPadding, 10.f, 0.f)
		[
			SNew(SImage)
			.Cursor(EMouseCursor::GrabHand)
			.Image(FAppStyle::GetBrush("VerticalBoxDragIndicatorShort"))
			.ColorAndOpacity_Lambda([this]()
			{
				return IsHovered() ?
					FLinearColor(1.f, 1.f, 1.f, 1.f) :
					FLinearColor(1.f, 1.f, 1.f, .8f);
			})
			.ToolTipText(NSLOCTEXT("ControlRigModuleDetails", "ReorderArrayTarget", "Drag to reorder"))
			.OnMouseButtonDown(FPointerEventHandler::CreateSP(this, &SModularRigHierarchyTreeItem::OnReorderHandleMouseButtonDown))
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0, TopPadding, 0, 0)
		[
			SNew(STextBlock)
			.Text(this, &SModularRigHierarchyTreeItem::GetModuleName, true)
			.Font(FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont"))
			.ColorAndOpacity_Lambda([this]()
			{
				if (WeakRigTreeElement.IsValid())
				{
					return WeakRigTreeElement.Pin()->GetTextColor();
				}
				return FSlateColor::UseForeground();
			})
		];
}

FRigElementKey SModularRigHierarchyTreeItem::GetArrayElementTargetKey(int32 InArrayIndex) const
{
	const TArray<FRigElementKey> Targets = GetTargetKeys();
	return Targets.IsValidIndex(InArrayIndex) ? Targets[InArrayIndex] : FRigElementKey();
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateConnectorActionButton(
	TSharedPtr<SButton>& OutButton,
	const FSlateBrush* InIcon,
	const FText& InToolTip,
	FOnClicked InOnClicked)
{
	// Icon fades subdued-to-bright on hover. Capturing OutButton by reference binds to the caller's member
	// (owned by this row), which outlives the button, so the hover query stays valid.
	const TAttribute<FSlateColor> HoverTint = TAttribute<FSlateColor>::CreateLambda([&OutButton]()
	{
		return OutButton.IsValid() && OutButton->IsHovered()
			? FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.8f))
			: FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.4f));
	});

	return
		SAssignNew(OutButton, SButton)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.ButtonStyle(FAppStyle::Get(), "NoBorder")
		.ButtonColorAndOpacity(HoverTint)
		.OnClicked(InOnClicked)
		.ContentPadding(1.f)
		.ToolTipText(InToolTip)
		[
			SNew(SImage)
			.ColorAndOpacity(HoverTint)
			.Image(InIcon)
		];
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateConnectorActionButtons()
{
	return
		SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			CreateConnectorActionButton(
				ResetConnectorButton,
				FSlateIcon(FAppStyle::Get().GetStyleSetName(), "PropertyWindow.DiffersFromDefault").GetIcon(),
				NSLOCTEXT("ControlRigModuleDetails", "Reset_Connector", "Reset Connector"),
				FOnClicked::CreateLambda([this]()
				{
					if (const TSharedPtr<UE::ControlRigEditor::FModularRigHierarchyViewModel> ViewModel = GetViewModel())
					{
						ViewModel->DisconnectConnector(ConnectorKey);
					}
					return FReply::Handled();
				}))
		]

		// Use button
		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			CreateConnectorActionButton(
				UseSelectedButton,
				FAppStyle::GetBrush("Icons.CircleArrowLeft"),
				NSLOCTEXT("ControlRigModuleDetails", "Use_Selected", "Use Selected"),
				FOnClicked::CreateLambda([this]()
				{
					if (const UModularRig* ModularRig = GetModularRig())
					{
						const TArray<FRigElementKey>& Selected = ModularRig->GetHierarchy()->GetSelectedKeys();
						if (Selected.Num() > 0)
						{
							if (const TSharedPtr<UE::ControlRigEditor::FModularRigHierarchyViewModel> ViewModel = GetViewModel())
							{
								if (UModularRigController* Controller = ViewModel->GetModularRigController())
								{
									const TArray<FRigElementKey> Targets = Controller->FilterTargetsForConnector(ConnectorKey, Selected);
									if (!Targets.IsEmpty())
									{
										ViewModel->ResolveConnector(ConnectorKey, Targets);
									}
								}
							}
						}
					}
					return FReply::Handled();
				}))
		]

		// Select in hierarchy button
		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			CreateConnectorActionButton(
				SelectElementButton,
				FAppStyle::GetBrush("Icons.Search"),
				NSLOCTEXT("ControlRigModuleDetails", "Select_Element", "Select Element"),
				FOnClicked::CreateLambda([this]()
				{
					if (const UModularRig* ModularRig = GetModularRig())
					{
						const FRigElementKeyRedirector& Redirector = ModularRig->GetElementKeyRedirector();
						if (const FRigElementKeyRedirector::FKeyArray* TargetKeys = Redirector.FindExternalKey(ConnectorKey))
						{
							bool bClearSelection = true;
							for (const FRigElementKey& TargetKey : *TargetKeys)
							{
								ModularRig->GetHierarchy()->GetController()->SelectElement(TargetKey, true, bClearSelection);
								bClearSelection = false;
							}
						}
					}
					return FReply::Handled();
				}))
		];
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateModuleClassWidget()
{
	return
		SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f, 0.f, 0.f)
		.AutoWidth()
		[
			SNew(STextBlock)
			.Text(this, &SModularRigHierarchyTreeItem::GetModuleAssetName)
			.Font(FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont"))
		];
}

TSharedRef<SWidget> SModularRigHierarchyTreeItem::CreateModuleTagsWidget()
{
	const TScriptInterface<const IRigVMAssetInterface> AssetInterface = GetModuleRigVMAsset();
	if (AssetInterface &&
		!AssetInterface->GetAssetVariant().Tags.IsEmpty())
	{
		const TSharedRef<SHorizontalBox> HorizontalBox = SNew(SHorizontalBox);
		for (const FRigVMTag& AssetTag : AssetInterface->GetAssetVariant().Tags)
		{
			HorizontalBox->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.f, 0.f)
			[
				SNew(SBorder)
				.Padding(2.f)
				.BorderImage(FControlRigEditorStyle::Get().GetBrush(TEXT("ModularRig.Tree.RoundedBox")))
				.BorderBackgroundColor(AssetTag.Color.CopyWithNewOpacity(0.45f))
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("NoBorder"))
					.Padding(FMargin(0.f, 1.f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(AssetTag.GetLabel()))
						.ColorAndOpacity(FSlateColor::UseForeground())
						.Font(FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont"))
						.ToolTipText(AssetTag.ToolTip)
					]
				]
			];
		}

		return HorizontalBox;
	}

	return SNullWidget::NullWidget;
}

FText SModularRigHierarchyTreeItem::GetModuleNameTooltip() const
{
	const FText Tooltip = [this]()
		{	
			constexpr bool bShortName = false;
			const FText FullName = GetModuleName(bShortName);

			const UModularRig* ModularRig = GetModularRig();
			URigHierarchy* Hierarchy = ModularRig ? ModularRig->GetHierarchy() : nullptr;
			const FRigConnectorElement* ConnectorElement = Hierarchy ? Cast<FRigConnectorElement>(Hierarchy->Find(ConnectorKey)) : nullptr;
			if (ConnectorElement &&
				!ConnectorElement->Settings.Description.IsEmpty())
			{
				const FText& ConnectorDescription = FText::FromString(ConnectorElement->Settings.Description);
				return FText::Format(FText::FromString("{0} - {1}"), FullName, ConnectorDescription);
			}
			else
			{
				return FullName;
			}
		}();

	constexpr bool bShortName = true;
	const FText ShortName = GetModuleName(bShortName);
	if (Tooltip.EqualTo(ShortName))
	{
		return FText();
	}
	else
	{
		return Tooltip;
	}
}

TSharedPtr<UE::ControlRigEditor::FModularRigHierarchyElementWarning> SModularRigHierarchyTreeItem::GetWarning() const
{
	const TSharedPtr<FModularRigHierarchyTreeElement> TreeElement = WeakRigTreeElement.Pin();
	return TreeElement.IsValid() ? TreeElement->GetWarning() : nullptr;
}

TArray<FRigElementKey> SModularRigHierarchyTreeItem::GetTargetKeys() const
{
	TArray<FRigElementKey> Result;
	if (const UModularRig* ModularRig = GetModularRig())
	{
		Result = ModularRig->GetModularRigModel().Connections.FindTargetsFromConnector(ConnectorKey);
	}
	return Result;
}

FText SModularRigHierarchyTreeItem::GetModuleName(bool bUseShortName) const
{
	if (WeakRigTreeElement.IsValid())
	{
		if (bUseShortName)
		{
			return (FText::FromName(WeakRigTreeElement.Pin()->GetShortModuleName()));
		}
		return (FText::FromName(WeakRigTreeElement.Pin()->GetModuleName()));
	}

	return FText::GetEmpty();
}

FText SModularRigHierarchyTreeItem::GetModuleAssetName() const
{
	const TScriptInterface<const IRigVMAssetInterface> AssetInterface = GetModuleRigVMAsset();
	const UObject* AssetObject = AssetInterface ? AssetInterface.GetObject() : nullptr;
	if (AssetObject)
	{
		return FText::FromString(AssetObject->GetName());
	}

	return FText::GetEmpty();
}

TSharedPtr<UE::ControlRigEditor::FModularRigHierarchyViewModel> SModularRigHierarchyTreeItem::GetViewModel() const
{
	const TSharedPtr<FModularRigHierarchyTreeElement> Element = WeakRigTreeElement.Pin();
	return Element.IsValid() ? Element->GetViewModel() : nullptr;
}

const UModularRig* SModularRigHierarchyTreeItem::GetModularRig() const
{
	const TSharedPtr<UE::ControlRigEditor::FModularRigHierarchyViewModel> ViewModel = GetViewModel();
	return ViewModel.IsValid() ? ViewModel->GetModularRig() : nullptr;
}

UControlRig* SModularRigHierarchyTreeItem::GetModuleRig() const
{
	const UModularRig* ModularRig = GetModularRig();

	const FRigModuleInstance* Module = ModularRig && WeakRigTreeElement.IsValid() ?
		ModularRig->FindModule(WeakRigTreeElement.Pin()->GetModuleName()) :
		nullptr;

	return Module ? Module->GetRig() : nullptr;
}

const TScriptInterface<const IRigVMEditorAssetInterface> SModularRigHierarchyTreeItem::GetModuleRigVMAsset() const
{
	const UControlRig* ModuleRig = GetModuleRig();

	if (ModuleRig &&
		ModuleRig->GetClass()->ClassGeneratedBy &&
		ModuleRig->GetClass()->ClassGeneratedBy->Implements<URigVMEditorAssetInterface>())
	{
		return TScriptInterface<const IRigVMEditorAssetInterface>(ModuleRig->GetClass()->ClassGeneratedBy);
	}

	if (ModuleRig)
	{
		if (TScriptInterface<IRigVMRuntimeAssetInterface> GeneratedByAsset = ModuleRig->GetGeneratedByAsset())
		{
			return TScriptInterface<const IRigVMEditorAssetInterface>(GeneratedByAsset->GetEditorOnlyData());
		}
	}

	return nullptr;
}

#undef LOCTEXT_NAMESPACE
