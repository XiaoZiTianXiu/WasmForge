// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SVariableWatch.h"

#include "AnimNextExports.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AssetRegistry/AssetData.h"
#include "Component/AnimNextComponent.h"
#include "EdGraphSchema_K2.h"
#include "EditorModeManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IDetailPropertyRow.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "InputCoreTypes.h"
#include "IRewindDebugger.h"
#include "IStructureDataProvider.h"
#include "IWorkspaceEditor.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "SPositiveActionButton.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleDefaults.h"
#include "Textures/SlateIcon.h"
#include "UAFVariableWatchSettings.h"
#include "UAF/Workspace/IDebugObjectSelector.h"
#include "UncookedOnlyUtils.h"
#include "UObject/ReflectedTypeAccessors.h"
#include "UObject/StructOnScope.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/Outliner/VariablesOutlinerEntryItem.h"
#include "Variables/SVariablePicker.h"
#include "Variables/StructDataCache.h"
#include "Variables/UAFNativeInputVariables.h"
#include "Variables/UAFVariableOverridesDefs.h"
#include "Variables/VariablePickerArgs.h"
#include "Common/Outliner/OutlinerDragDropOps.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SExpanderArrow.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/STableRow.h"
#include "Workspace/AnimNextWorkspaceEditorMode.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::SVariableWatch"

namespace UE::UAF::Editor
{

static const FName ColumnId_VariableName(TEXT("VariableName"));
static const FName ColumnId_VariableValue(TEXT("VariableValue"));

// Poll variable values at 10fps to avoid excessive UI update cost
static constexpr double VariableWatchRefreshInterval = 0.1;

namespace Private
{

// Same contract as FInstancePropertyBagStructureDataProvider, but holds a share of the bag rather
// than a bare reference to it. The row generators outlive this widget's own members during Slate
// teardown, and a dangling bag reference there crashes on the way out.
class FSharedPropertyBagDataProvider : public IStructureDataProvider
{
public:
	explicit FSharedPropertyBagDataProvider(const TSharedRef<FInstancedPropertyBag>& InBag)
		: Bag(InBag)
	{
	}

	virtual bool IsValid() const override
	{
		return Bag->IsValid();
	}

	virtual const UStruct* GetBaseStructure() const override
	{
		return Bag->IsValid() ? Bag->GetPropertyBagStruct() : nullptr;
	}

	virtual void GetInstances(TArray<TSharedPtr<FStructOnScope>>& OutInstances, const UStruct* ExpectedBaseStructure) const override
	{
		if (!Bag->IsValid())
		{
			return;
		}

		const UStruct* Struct = Bag->GetPropertyBagStruct();
		if (ExpectedBaseStructure != nullptr && Struct == ExpectedBaseStructure)
		{
			OutInstances.Add(MakeShared<FStructOnScope>(Struct, Bag->GetMutableValue().GetMemory()));
		}
	}

private:
	TSharedRef<FInstancedPropertyBag> Bag;
};

// Resolves a dragged outliner item to the variable it declares. Mirrors the resolution
// FVariablesOutlinerMode does when it builds the drag operation.
static bool GetDraggedVariable(const FVariablesOutlinerEntryItem& InItem, FAnimNextVariableReference& OutVariable, FAnimNextParamType& OutType, EUAFVariableScope& OutScope)
{
	// The concrete entry's accessors are friend-gated; the variable interface is the way in
	if (const IUAFRigVMVariableInterface* Variable = Cast<IUAFRigVMVariableInterface>(InItem.WeakEntry.Get()))
	{
		// Entries live in the editor data of the asset that declares them, which holds whether
		// the variable was reached directly or through another asset's shared-variables entry.
		// UUAFSystem derives from UUAFSharedVariables, so this covers both asset kinds.
		const UUAFSharedVariables* Asset = InItem.WeakEntry->GetTypedOuter<UUAFSharedVariables>();
		if (Asset == nullptr)
		{
			return false;
		}

		OutVariable = FAnimNextVariableReference::FromNameAndGuid(Variable->GetVariableName(), Variable->GetGuid(), Asset);
		OutType = Variable->GetType();
		OutScope = Variable->GetVariableScope();
		return true;
	}

	if (const FProperty* Property = InItem.PropertyPath.Get())
	{
		const UScriptStruct* OwnerStruct = Property->GetOwnerStruct() != nullptr ? Cast<UScriptStruct>(Property->GetOwnerStruct()) : nullptr;
		if (OwnerStruct == nullptr)
		{
			return false;
		}

		OutVariable = FAnimNextVariableReference::FromProperty(Property, OwnerStruct);
		OutType = FAnimNextParamType::FromProperty(Property);

		OutScope = IsNativeInputVariablesStruct(OwnerStruct) ? EUAFVariableScope::Input : EUAFVariableScope::Internal;
		return true;
	}

	return false;
}

// Looks up a picked variable's declared scope on its owning asset or native shared variables struct.
// The picker works from asset registry exports, which carry no scope, so the owner is consulted directly.
static EUAFVariableScope FindDeclaredScope(const FAnimNextVariableReference& InVariable)
{
	if (UUAFRigVMAsset* Asset = const_cast<UUAFRigVMAsset*>(Cast<UUAFRigVMAsset>(InVariable.GetObject().Get())))
	{
		if (const IUAFRigVMVariableInterface* Variable = Cast<IUAFRigVMVariableInterface>(UUAFRigVMAssetLibrary::FindEntry(Asset, InVariable.GetName())))
		{
			return Variable->GetVariableScope();
		}
	}
	else if (const UScriptStruct* Struct = Cast<UScriptStruct>(InVariable.GetObject().Get()))
	{
		return FStructDataCache::GetStructInfo(Struct)->GetVariableScope(InVariable.GetName());
	}

	if (IsNativeInputVariablesStruct(Cast<UScriptStruct>(InVariable.GetObject().Get())))
	{
		return EUAFVariableScope::Input;
	}

	return EUAFVariableScope::Internal;
}

// Collects every generated node that maps to a top-level property, keyed by that property's name.
// The generator wraps bag properties in a category node, so the roots are not the properties.
static void CollectValueNodes(TConstArrayView<TSharedRef<IDetailTreeNode>> InNodes, TMap<FName, TSharedPtr<IDetailTreeNode>>& OutNodes)
{
	for (const TSharedRef<IDetailTreeNode>& Node : InNodes)
	{
		if (const TSharedPtr<IDetailPropertyRow> Row = Node->GetRow())
		{
			if (const TSharedPtr<IPropertyHandle> Handle = Row->GetPropertyHandle())
			{
				if (const FProperty* Property = Handle->GetProperty())
				{
					OutNodes.Add(Property->GetFName(), Node);
					continue;
				}
			}
		}

		TArray<TSharedRef<IDetailTreeNode>> Children;
		Node->GetChildren(Children);
		CollectValueNodes(Children, OutNodes);
	}
}

} // end namespace Private

// One row of the watch table: a group header, or a variable's name and value.
class SVariableWatchRow : public SMultiColumnTableRow<SVariableWatch::FItemPtr>
{
public:
	SLATE_BEGIN_ARGS(SVariableWatchRow)
	{}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const SVariableWatch::FItemPtr& InItem, const TSharedRef<STableViewBase>& InOwnerTableView, const TSharedRef<SVariableWatch>& InWatch)
	{
		Item = InItem;
		Watch = InWatch;

		FSuperRowType::FArguments RowArgs;
		RowArgs.OnCanAcceptDrop(this, &SVariableWatchRow::HandleCanAcceptDrop);
		RowArgs.OnAcceptDrop(this, &SVariableWatchRow::HandleAcceptDrop);

		FSuperRowType::Construct(RowArgs, InOwnerTableView);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& InColumnId) override
	{
		if (InColumnId == ColumnId_VariableName)
		{
			switch (Item->Kind)
			{
			case FVariableWatchItem::EKind::Group:
				return MakeGroupNameWidget();
			case FVariableWatchItem::EKind::StructMember:
				return MakeStructMemberNameWidget();
			default:
				return MakeVariableNameWidget();
			}
		}

		if (InColumnId == ColumnId_VariableValue)
		{
			switch (Item->Kind)
			{
			case FVariableWatchItem::EKind::Variable:
				return MakeVariableValueWidget();
			case FVariableWatchItem::EKind::StructMember:
				return MakeStructMemberValueWidget();
			default:
				return SNullWidget::NullWidget;
			}
		}

		return SNullWidget::NullWidget;
	}

	void EnterRenameMode()
	{
		if (GroupNameText.IsValid())
		{
			GroupNameText->EnterEditingMode();
		}
	}

	// Group rows read as Details Panel categories: the header fill spans every column, which a
	// per-column widget cannot do. Selection still wins, since Delete and F2 act on it.
	virtual const FSlateBrush* GetBorder() const override
	{
		if (Item.IsValid() && Item->Kind == FVariableWatchItem::EKind::Group && !IsSelected() && !IsHovered())
		{
			return FAppStyle::Get().GetBrush("DetailsView.CategoryTop");
		}

		return FSuperRowType::GetBorder();
	}

private:
	TSharedRef<SWidget> MakeGroupNameWidget()
	{
		return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			// Draws TreeArrow_Collapsed/Expanded, matching the category disclosure arrow
			SNew(SExpanderArrow, SharedThis(this))
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		[
			SAssignNew(GroupNameText, SInlineEditableTextBlock)
			.Font(FAppStyle::Get().GetFontStyle("DetailsView.CategoryFontStyle"))
			.Text_Lambda([this]()
			{
				return FText::FromString(Item->GroupName);
			})
			.OnTextCommitted_Lambda([this](const FText& InNewText, ETextCommit::Type)
			{
				if (const TSharedPtr<SVariableWatch> WatchPtr = Watch.Pin())
				{
					WatchPtr->RenameGroup(Item, InNewText.ToString());
				}
			})
		];
	}

	TSharedRef<SWidget> MakeVariableNameWidget()
	{
		const FEdGraphPinType PinType = UncookedOnly::FUtils::GetPinTypeFromParamType(Item->Type);

		return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SExpanderArrow, SharedThis(this))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SImage)
			.Image(FBlueprintEditorUtils::GetIconFromPin(PinType, true))
			.ColorAndOpacity(GetDefault<UEdGraphSchema_K2>()->GetPinTypeColor(PinType))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.TextStyle(FAppStyle::Get(), TEXT("SmallText"))
			.Text(FText::FromName(Item->Variable.GetName()))
			.ColorAndOpacity_Lambda([this]()
			{
				return IsValueUnavailable() ? FSlateColor::UseSubduedForeground() : FSlateColor::UseForeground();
			})
			.ToolTipText(FText::Format(LOCTEXT("VariableRowTooltip", "{0}\n{1}\nScope: {2}"),
				FText::FromName(Item->Variable.GetName()),
				FText::FromString(Item->Variable.GetObject() != nullptr ? Item->Variable.GetObject()->GetPathName() : FString()),
				UEnum::GetDisplayValueAsText(Item->Scope)))
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		.Padding(4.0f, 0.0f, 0.0f, 0.0f)
		[
			SNew(STextBlock)
			.TextStyle(FAppStyle::Get(), TEXT("SmallText"))
			.Text(LOCTEXT("ValueUnavailable", "(not running)"))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.ToolTipText(LOCTEXT("ValueUnavailableTooltip", "This variable could not be read from the selected debug target. Either nothing is running, or the variable does not resolve on the target's system. While the Rewind Debugger is recording, values come from the recording, which only holds shared and input variables."))
			.Visibility_Lambda([this]()
			{
				return IsValueUnavailable() ? EVisibility::Visible : EVisibility::Collapsed;
			})
		];
	}

	// An overridden variable shows the value it pushes, so only a non-overridden one can be unavailable
	bool IsValueUnavailable() const
	{
		return !Item->bValueResolved && !Item->bOverrideEnabled;
	}

	TSharedRef<SWidget> MakeVariableValueWidget()
	{
		const TSharedPtr<SVariableWatch> WatchPtr = Watch.Pin();
		if (!WatchPtr.IsValid())
		{
			return SNullWidget::NullWidget;
		}

		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			// Drawn with the Details panel's override glyphs, so an overridden variable reads the same as an overridden property
			SNew(SCheckBox)
			.UncheckedImage(FAppStyle::Get().GetBrush("DetailsView.OverrideNone"))
			.UncheckedHoveredImage(FAppStyle::Get().GetBrush("DetailsView.OverrideNone.Hovered"))
			.UncheckedPressedImage(FAppStyle::Get().GetBrush("DetailsView.OverrideNone.Hovered"))
			.CheckedImage(FAppStyle::Get().GetBrush("DetailsView.OverrideHere"))
			.CheckedHoveredImage(FAppStyle::Get().GetBrush("DetailsView.OverrideHere.Hovered"))
			.CheckedPressedImage(FAppStyle::Get().GetBrush("DetailsView.OverrideHere.Hovered"))
			.BackgroundImage(FStyleDefaults::GetNoBrush())
			.BackgroundHoveredImage(FStyleDefaults::GetNoBrush())
			.BackgroundPressedImage(FStyleDefaults::GetNoBrush())
			.ToolTipText(LOCTEXT("OverrideToggleTooltip", "Override this variable's value on the debug target. While enabled, the running system is stomped with the value entered here at the start of every Run Anim Node."))
			.IsChecked_Lambda([this]()
			{
				return Item->bOverrideEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			})
			.OnCheckStateChanged_Lambda([this](ECheckBoxState InState)
			{
				if (const TSharedPtr<SVariableWatch> Pinned = Watch.Pin())
				{
					Pinned->SetOverrideEnabled(Item, InState == ECheckBoxState::Checked);
				}
			})
		];

		const FNodeWidgets Widgets = WatchPtr->GetValueNodeWidgets(Item->ValueName, {}, Item->bOverrideEnabled);
		const TSharedPtr<SWidget> ValueWidget = Widgets.ValueWidget.IsValid() ? Widgets.ValueWidget : Widgets.WholeRowWidget;

		if (ValueWidget.IsValid())
		{
			Row->AddSlot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				// A non-overridden row mirrors the running system, so it reads rather than edits
				.IsEnabled(Item->bOverrideEnabled)
				[
					ValueWidget.ToSharedRef()
				]
			];
		}
		else if (!Item->Children.IsEmpty())
		{
			// A plain struct has no inline editor of its own; its members are the expandable rows
			// below, so leave the value column empty rather than calling the type unsupported
			Row->AddSlot()
			.FillWidth(1.0f)
			[
				SNullWidget::NullWidget
			];
		}
		else
		{
			Row->AddSlot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.TextStyle(FAppStyle::Get(), TEXT("SmallText"))
				.Text(LOCTEXT("UnsupportedValueType", "<unsupported type>"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
		}

		return Row;
	}

	// Struct members reuse the generated node's own name widget, so nested rows read exactly as
	// they do in a Details Panel, tooltips and all
	TSharedRef<SWidget> MakeStructMemberNameWidget()
	{
		const TSharedPtr<SVariableWatch> WatchPtr = Watch.Pin();
		if (!WatchPtr.IsValid())
		{
			return SNullWidget::NullWidget;
		}

		const FNodeWidgets Widgets = WatchPtr->GetValueNodeWidgets(Item->ValueName, Item->NodePath, /*bOverride*/false);

		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SExpanderArrow, SharedThis(this))
		];

		if (Widgets.NameWidget.IsValid())
		{
			Row->AddSlot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				Widgets.NameWidget.ToSharedRef()
			];
		}

		return Row;
	}

	TSharedRef<SWidget> MakeStructMemberValueWidget()
	{
		const TSharedPtr<SVariableWatch> WatchPtr = Watch.Pin();
		const SVariableWatch::FItemPtr OwningVariable = Item->OwningVariable.Pin();
		if (!WatchPtr.IsValid() || !OwningVariable.IsValid())
		{
			return SNullWidget::NullWidget;
		}

		// Overrides are per variable and cover the whole value, so a member follows its
		// variable's toggle rather than carrying one of its own. Editing a member while the
		// variable is overridden re-serializes the whole struct on the way out.
		const bool bOverrideEnabled = OwningVariable->bOverrideEnabled;

		const FNodeWidgets Widgets = WatchPtr->GetValueNodeWidgets(Item->ValueName, Item->NodePath, bOverrideEnabled);
		const TSharedPtr<SWidget> ValueWidget = Widgets.ValueWidget.IsValid() ? Widgets.ValueWidget : Widgets.WholeRowWidget;
		if (!ValueWidget.IsValid())
		{
			return SNullWidget::NullWidget;
		}

		return SNew(SBox)
		.IsEnabled(bOverrideEnabled)
		[
			ValueWidget.ToSharedRef()
		];
	}

	TOptional<EItemDropZone> HandleCanAcceptDrop(const FDragDropEvent& InDragDropEvent, EItemDropZone InDropZone, SVariableWatch::FItemPtr InItem) const
	{
		if (!InDragDropEvent.GetOperationAs<FVariableDragDropOp>().IsValid())
		{
			return TOptional<EItemDropZone>();
		}

		// Dropping anywhere on a row means "into this row's group", so there is no meaningful
		// above/below distinction to offer
		return EItemDropZone::OntoItem;
	}

	FReply HandleAcceptDrop(const FDragDropEvent& InDragDropEvent, EItemDropZone InDropZone, SVariableWatch::FItemPtr InItem)
	{
		const TSharedPtr<FVariableDragDropOp> Operation = InDragDropEvent.GetOperationAs<FVariableDragDropOp>();
		const TSharedPtr<SVariableWatch> WatchPtr = Watch.Pin();
		if (!Operation.IsValid() || !WatchPtr.IsValid())
		{
			return FReply::Unhandled();
		}

		const TSharedPtr<FVariablesOutlinerEntryItem> DraggedItem = Operation->WeakItem.Pin();
		if (!DraggedItem.IsValid())
		{
			return FReply::Unhandled();
		}

		FAnimNextVariableReference Variable;
		FAnimNextParamType Type;
		EUAFVariableScope Scope = EUAFVariableScope::Internal;
		if (!Private::GetDraggedVariable(*DraggedItem, Variable, Type, Scope))
		{
			return FReply::Unhandled();
		}

		// A member row stands in for its variable, so a drop onto one lands in that variable's group
		const SVariableWatch::FItemPtr DropTarget = InItem->Kind == FVariableWatchItem::EKind::StructMember ? InItem->OwningVariable.Pin() : InItem;
		const SVariableWatch::FItemPtr TargetGroup = DropTarget.IsValid() && DropTarget->Kind == FVariableWatchItem::EKind::Group
			? DropTarget
			: (DropTarget.IsValid() ? DropTarget->ParentGroup.Pin() : nullptr);

		WatchPtr->AddVariable(Variable, Type, Scope, TargetGroup);

		return FReply::Handled();
	}

	SVariableWatch::FItemPtr Item;
	TWeakPtr<SVariableWatch> Watch;
	TSharedPtr<SInlineEditableTextBlock> GroupNameText;
};

void SVariableWatch::Construct(const FArguments& InArgs, const TWeakPtr<UE::Workspace::IWorkspaceEditor>& InWorkspaceEditor)
{
	WorkspaceEditor = InWorkspaceEditor;

	const TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditorPtr = InWorkspaceEditor.Pin();
	if (!WorkspaceEditorPtr.IsValid())
	{
		return;
	}

	// The workspace's UAF editor mode owns the debug object selector but is not active yet when
	// this widget is built, so binding waits for the mode to be entered
	WorkspaceEditorPtr->GetEditorModeManager().OnEditorModeIDChanged().AddSP(this, &SVariableWatch::HandleWorkspaceEditorModeChanged);

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::Get().LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

	FPropertyRowGeneratorArgs GeneratorArgs;
	GeneratorArgs.bShouldShowHiddenProperties = true;
	LiveValueGenerator = PropertyEditorModule.CreatePropertyRowGenerator(GeneratorArgs);
	OverrideValueGenerator = PropertyEditorModule.CreatePropertyRowGenerator(GeneratorArgs);

	OverrideValueGenerator->OnFinishedChangingProperties().AddSP(this, &SVariableWatch::HandleOverrideValueChanged);

	TreeView = SNew(STreeView<FItemPtr>)
		.TreeItemsSource(&RootItems)
		.SelectionMode(ESelectionMode::Multi)
		.OnGenerateRow(this, &SVariableWatch::TreeView_OnGenerateRow)
		.OnGetChildren(this, &SVariableWatch::TreeView_OnGetChildren)
		.OnExpansionChanged(this, &SVariableWatch::TreeView_OnExpansionChanged)
		.OnContextMenuOpening(this, &SVariableWatch::TreeView_OnContextMenuOpening)
		.HeaderRow(
			SNew(SHeaderRow)
			+ SHeaderRow::Column(ColumnId_VariableName)
			.DefaultLabel(LOCTEXT("ColumnLabel_VariableName", "Variable"))
			.FillWidth(0.5f)
			+ SHeaderRow::Column(ColumnId_VariableValue)
			.DefaultLabel(LOCTEXT("ColumnLabel_VariableValue", "Value"))
			.FillWidth(0.5f)
		);

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			MakeToolbar()
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("Brushes.Recessed"))
			.BorderBackgroundColor_Lambda([this]()
			{
				return bDragOver ? FAppStyle::Get().GetSlateColor("Colors.AccentBlue") : FLinearColor::White;
			})
			[
				TreeView.ToSharedRef()
			]
		]
	];

	LoadState();
}

SVariableWatch::~SVariableWatch()
{
	// Closing the tab must not leave a component being stomped by overrides nobody can see
	ClearOverridesFromTarget();
}

TSharedRef<SWidget> SVariableWatch::MakeToolbar()
{
	FVariablePickerArgs PickerArgs;
	PickerArgs.FlagInclusionFilter = EAnimNextExportedVariableFlags::Declared;

	// SVariablePicker leaves the menu open on pick; SVariablePickerCombo is the only thing that
	// normally closes it, and this button hosts the picker directly
	PickerArgs.OnVariablePicked = FOnVariablePicked::CreateSPLambda(this, [this](const FAnimNextSoftVariableReference& InSoftVariableReference, const FAnimNextParamType& InType)
	{
		FSlateApplication::Get().DismissAllMenus();
		HandleVariablePicked(InSoftVariableReference, InType);
	});

	// The picker enumerates every variable in the asset registry, which is far more than this
	// workspace can debug
	PickerArgs.OnFilterVariable = FOnFilterVariable::CreateSP(this, &SVariableWatch::FilterPickedVariable);

	return SNew(SHorizontalBox)
	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(4.0f, 2.0f)
	[
		SNew(SPositiveActionButton)
		.Text(LOCTEXT("AddVariableButton", "Add Variable"))
		.ToolTipText(LOCTEXT("AddVariableButtonTooltip", "Watch a variable declared by an asset in this workspace. Variables can also be dragged in from the Variables tab."))
		.Icon(FAppStyle::Get().GetBrush("Icons.Plus"))
		.OnGetMenuContent_Lambda([this, PickerArgs]()
		{
			return SNew(SBox)
			.WidthOverride(320.0f)
			.HeightOverride(400.0f)
			[
				SNew(SVariablePicker)
				.Args(PickerArgs)
			];
		})
	]
	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(0.0f, 2.0f)
	[
		SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.ToolTipText(LOCTEXT("AddGroupButtonTooltip", "Add a named group to organise watched variables."))
		.OnClicked(this, &SVariableWatch::HandleAddGroupClicked)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SImage)
				.Image(FAppStyle::Get().GetBrush("Icons.FolderClosed"))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.TextStyle(FAppStyle::Get(), TEXT("SmallText"))
				.Text(LOCTEXT("AddGroupButton", "Add Group"))
			]
		]
	]
	+ SHorizontalBox::Slot()
	.FillWidth(1.0f)
	[
		SNullWidget::NullWidget
	]
	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(0.0f, 2.0f, 4.0f, 2.0f)
	[
		SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.ToolTipText(LOCTEXT("ClearOverridesButtonTooltip", "Turn off every override, letting all watched variables evaluate normally again."))
		.IsEnabled(this, &SVariableWatch::HasAnyOverrideEnabled)
		.OnClicked(this, &SVariableWatch::HandleClearOverridesClicked)
		[
			SNew(STextBlock)
			.TextStyle(FAppStyle::Get(), TEXT("SmallText"))
			.Text(LOCTEXT("ClearOverridesButton", "Clear Overrides"))
		]
	];
}

EFilterVariableResult SVariableWatch::FilterPickedVariable(const FAnimNextSoftVariableReference& InSoftVariableReference) const
{
	const TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditorPtr = WorkspaceEditor.Pin();
	if (!WorkspaceEditorPtr.IsValid())
	{
		return EFilterVariableResult::Exclude;
	}

	TArray<FAssetData> WorkspaceAssets;
	WorkspaceEditorPtr->GetAssets(WorkspaceAssets, /*bIncludeAssetReferences*/true);

	return IsVariableOwnedByAssets(InSoftVariableReference, WorkspaceAssets) ? EFilterVariableResult::Include : EFilterVariableResult::Exclude;
}

void SVariableWatch::HandleVariablePicked(const FAnimNextSoftVariableReference& InSoftVariableReference, const FAnimNextParamType& InType)
{
	const FAnimNextVariableReference Variable(InSoftVariableReference);
	if (!Variable.IsValid())
	{
		return;
	}

	AddVariable(Variable, InType, Private::FindDeclaredScope(Variable), nullptr);
}

FReply SVariableWatch::HandleAddGroupClicked()
{
	const FItemPtr NewGroup = AddGroup(LOCTEXT("NewGroupName", "New Group").ToString());

	// Straight into rename, so a new group does not sit there called "New Group"
	if (NewGroup.IsValid() && TreeView.IsValid())
	{
		TreeView->SetSelection(NewGroup);
		if (const TSharedPtr<ITableRow> Row = TreeView->WidgetFromItem(NewGroup))
		{
			StaticCastSharedPtr<SVariableWatchRow>(Row)->EnterRenameMode();
		}
	}

	return FReply::Handled();
}

FReply SVariableWatch::HandleClearOverridesClicked()
{
	for (const FItemPtr& Variable : Variables)
	{
		Variable->bOverrideEnabled = false;
	}

	// Clears on the target restore every captured pre-override value
	ClearOverridesFromTarget();

	SaveState();

	// Value columns swap back to the live bag and go read-only
	if (TreeView.IsValid())
	{
		TreeView->RebuildList();
	}

	return FReply::Handled();
}

bool SVariableWatch::HasAnyOverrideEnabled() const
{
	return Variables.ContainsByPredicate([](const FItemPtr& InVariable)
	{
		return InVariable->bOverrideEnabled;
	});
}

void SVariableWatch::HandleWorkspaceEditorModeChanged(const FEditorModeID& InEditorModeId, bool bIsEnteringMode)
{
	if (InEditorModeId != UAnimNextWorkspaceEditorMode::EM_AnimNextWorkspace)
	{
		return;
	}

	const TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditorPtr = WorkspaceEditor.Pin();
	if (!WorkspaceEditorPtr.IsValid())
	{
		return;
	}

	if (!bIsEnteringMode)
	{
		ClearOverridesFromTarget();
		return;
	}

	UAnimNextWorkspaceEditorMode* EditorMode = Cast<UAnimNextWorkspaceEditorMode>(WorkspaceEditorPtr->GetEditorModeManager().GetActiveScriptableMode(UAnimNextWorkspaceEditorMode::EM_AnimNextWorkspace));
	if (ensure(EditorMode != nullptr))
	{
		EditorMode->GetDebugObjectSelector()->RegisterOnDebugObjectChanged(
			IDebugObjectSelector::FOnDebugObjectChanged::FDelegate::CreateSP(this, &SVariableWatch::HandleWorkspaceDebugObjectChanged));
	}
}

void SVariableWatch::HandleWorkspaceDebugObjectChanged()
{
	// Withdraw from the component we were stomping before following the selection, otherwise it
	// keeps running with overrides that are no longer on screen
	ClearOverridesFromTarget();
	PushOverridesToTarget();
}

TSharedPtr<IDebugObjectSelector> SVariableWatch::GetDebugObjectSelector() const
{
	const TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditorPtr = WorkspaceEditor.Pin();
	if (!WorkspaceEditorPtr.IsValid())
	{
		return nullptr;
	}

	UAnimNextWorkspaceEditorMode* EditorMode = Cast<UAnimNextWorkspaceEditorMode>(WorkspaceEditorPtr->GetEditorModeManager().GetActiveScriptableMode(UAnimNextWorkspaceEditorMode::EM_AnimNextWorkspace));
	if (EditorMode == nullptr)
	{
		return nullptr;
	}

	return EditorMode->GetDebugObjectSelector();
}

UUAFComponent* SVariableWatch::GetDebugTarget() const
{
	const TSharedPtr<IDebugObjectSelector> Selector = GetDebugObjectSelector();
	if (!Selector.IsValid())
	{
		return nullptr;
	}

	return Cast<UUAFComponent>(Selector->GetDebugObject().Object.Get());
}

void SVariableWatch::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	TimeSinceLastRefresh += InDeltaTime;
	if (TimeSinceLastRefresh >= VariableWatchRefreshInterval)
	{
		TimeSinceLastRefresh = 0.0;
		RefreshLiveValues();
	}
}

FReply SVariableWatch::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Delete && TreeView.IsValid())
	{
		const TArray<FItemPtr> Selection = TreeView->GetSelectedItems();
		if (!Selection.IsEmpty())
		{
			RemoveItems(Selection);
			return FReply::Handled();
		}
	}

	if (InKeyEvent.GetKey() == EKeys::F2 && TreeView.IsValid())
	{
		const TArray<FItemPtr> Selection = TreeView->GetSelectedItems();
		if (Selection.Num() == 1 && Selection[0]->Kind == FVariableWatchItem::EKind::Group)
		{
			if (const TSharedPtr<ITableRow> Row = TreeView->WidgetFromItem(Selection[0]))
			{
				StaticCastSharedPtr<SVariableWatchRow>(Row)->EnterRenameMode();
				return FReply::Handled();
			}
		}
	}

	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

void SVariableWatch::OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	bDragOver = DragDropEvent.GetOperationAs<FVariableDragDropOp>().IsValid();
}

void SVariableWatch::OnDragLeave(const FDragDropEvent& DragDropEvent)
{
	bDragOver = false;
}

FReply SVariableWatch::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	return DragDropEvent.GetOperationAs<FVariableDragDropOp>().IsValid() ? FReply::Handled() : FReply::Unhandled();
}

FReply SVariableWatch::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	bDragOver = false;

	const TSharedPtr<FVariableDragDropOp> Operation = DragDropEvent.GetOperationAs<FVariableDragDropOp>();
	if (!Operation.IsValid())
	{
		return FReply::Unhandled();
	}

	const TSharedPtr<FVariablesOutlinerEntryItem> DraggedItem = Operation->WeakItem.Pin();
	if (!DraggedItem.IsValid())
	{
		return FReply::Unhandled();
	}

	FAnimNextVariableReference Variable;
	FAnimNextParamType Type;
	EUAFVariableScope Scope = EUAFVariableScope::Internal;
	if (!Private::GetDraggedVariable(*DraggedItem, Variable, Type, Scope))
	{
		return FReply::Unhandled();
	}

	// Dropped on the widget rather than a row, so it lands ungrouped
	AddVariable(Variable, Type, Scope, nullptr);

	return FReply::Handled();
}

TSharedRef<ITableRow> SVariableWatch::TreeView_OnGenerateRow(FItemPtr InItem, const TSharedRef<STableViewBase>& InOwnerTable)
{
	return SNew(SVariableWatchRow, InItem, InOwnerTable, SharedThis(this));
}

void SVariableWatch::TreeView_OnGetChildren(FItemPtr InItem, TArray<FItemPtr>& OutChildren)
{
	// Groups hold their variables; variables and members hold the members of a struct or
	// container value
	OutChildren = InItem->Children;
}

void SVariableWatch::TreeView_OnExpansionChanged(FItemPtr InItem, bool bInExpanded)
{
	if (InItem->Kind == FVariableWatchItem::EKind::Group && InItem->bExpanded != bInExpanded)
	{
		InItem->bExpanded = bInExpanded;
		SaveState();
	}
}

TSharedPtr<SWidget> SVariableWatch::TreeView_OnContextMenuOpening()
{
	if (!TreeView.IsValid())
	{
		return nullptr;
	}

	const TArray<FItemPtr> Selection = TreeView->GetSelectedItems();
	if (Selection.IsEmpty())
	{
		return nullptr;
	}

	FMenuBuilder MenuBuilder(/*bInShouldCloseWindowAfterMenuSelection*/true, nullptr);

	MenuBuilder.BeginSection("VariableWatchActions", LOCTEXT("VariableWatchActionsSection", "Variable Watch"));
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("RemoveEntries", "Remove"),
			LOCTEXT("RemoveEntriesTooltip", "Stop watching the selected variables. Removing a group also removes the variables inside it."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Delete"),
			FUIAction(FExecuteAction::CreateSPLambda(this, [this, Selection]()
			{
				RemoveItems(Selection);
			})));

		if (Selection.Num() == 1 && Selection[0]->Kind == FVariableWatchItem::EKind::Group)
		{
			const FItemPtr Group = Selection[0];
			MenuBuilder.AddMenuEntry(
				LOCTEXT("RenameGroup", "Rename"),
				LOCTEXT("RenameGroupTooltip", "Rename this group."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Edit"),
				FUIAction(FExecuteAction::CreateSPLambda(this, [this, Group]()
				{
					if (const TSharedPtr<ITableRow> Row = TreeView->WidgetFromItem(Group))
					{
						StaticCastSharedPtr<SVariableWatchRow>(Row)->EnterRenameMode();
					}
				})));
		}

		const bool bAnyVariableSelected = Selection.ContainsByPredicate([](const FItemPtr& InItem)
		{
			return InItem->Kind == FVariableWatchItem::EKind::Variable;
		});

		if (bAnyVariableSelected)
		{
			MenuBuilder.AddSubMenu(
				LOCTEXT("MoveToGroup", "Move To Group"),
				LOCTEXT("MoveToGroupTooltip", "Move the selected variables into a group."),
				FNewMenuDelegate::CreateSP(this, &SVariableWatch::BuildMoveToGroupMenu, Selection));
		}
	}
	MenuBuilder.EndSection();

	return MenuBuilder.MakeWidget();
}

void SVariableWatch::BuildMoveToGroupMenu(FMenuBuilder& InMenuBuilder, TArray<FItemPtr> InSelection)
{
	InMenuBuilder.AddMenuEntry(
		LOCTEXT("MoveToNoGroup", "None"),
		LOCTEXT("MoveToNoGroupTooltip", "Move the selected variables out of any group."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateSPLambda(this, [this, InSelection]()
		{
			for (const FItemPtr& Item : InSelection)
			{
				if (Item->Kind == FVariableWatchItem::EKind::Variable)
				{
					MoveVariableToGroup(Item, nullptr);
				}
			}
		})));

	for (const FItemPtr& Group : Groups)
	{
		InMenuBuilder.AddMenuEntry(
			FText::FromString(Group->GroupName),
			FText::Format(LOCTEXT("MoveToNamedGroupTooltip", "Move the selected variables into '{0}'."), FText::FromString(Group->GroupName)),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.FolderClosed"),
			FUIAction(FExecuteAction::CreateSPLambda(this, [this, InSelection, Group]()
			{
				for (const FItemPtr& Item : InSelection)
				{
					if (Item->Kind == FVariableWatchItem::EKind::Variable)
					{
						MoveVariableToGroup(Item, Group);
					}
				}
			})));
	}
}

void SVariableWatch::RefreshTree()
{
	RootItems.Reset();

	// Ungrouped variables above every group, so the things watched ad hoc stay in view
	for (const FItemPtr& Variable : Variables)
	{
		if (!Variable->ParentGroup.IsValid())
		{
			RootItems.Add(Variable);
		}
	}

	for (const FItemPtr& Group : Groups)
	{
		Group->Children.Reset();
		for (const FItemPtr& Variable : Variables)
		{
			if (Variable->ParentGroup.Pin() == Group)
			{
				Group->Children.Add(Variable);
			}
		}
		RootItems.Add(Group);
	}

	if (TreeView.IsValid())
	{
		for (const FItemPtr& Group : Groups)
		{
			TreeView->SetItemExpansion(Group, Group->bExpanded);
		}

		TreeView->RequestTreeRefresh();
	}
}

SVariableWatch::FItemPtr SVariableWatch::AddVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, EUAFVariableScope InScope, const FItemPtr& InGroup)
{
	if (!InVariable.IsValid() || !InType.IsValid())
	{
		return nullptr;
	}

	// Already watched: treat a repeat drop as a request to move it rather than duplicate it
	if (const FItemPtr* Existing = Variables.FindByPredicate([&InVariable](const FItemPtr& InItem)
		{
			return InItem->Variable == InVariable;
		}))
	{
		MoveVariableToGroup(*Existing, InGroup);
		return *Existing;
	}

	const FItemPtr NewItem = MakeShared<FVariableWatchItem>();
	NewItem->Kind = FVariableWatchItem::EKind::Variable;
	NewItem->Variable = InVariable;
	NewItem->Type = InType;
	NewItem->Scope = InScope;
	NewItem->ValueName = FName(*FString::Printf(TEXT("%s_%d"), *InVariable.GetName().ToString(), NextValueSlotId++));
	NewItem->ParentGroup = InGroup;

	Variables.Add(NewItem);

	AddValueSlot(*NewItem);
	RefreshTree();
	SaveState();

	return NewItem;
}

void SVariableWatch::RemoveItems(TConstArrayView<FItemPtr> InItems)
{
	TArray<FName> RemovedValueNames;

	// Copied because removing a group pulls its children in, and the caller's view may alias
	// the tree's selection array
	TArray<FItemPtr> ItemsToRemove(InItems);

	for (const FItemPtr& Item : ItemsToRemove)
	{
		if (Item->Kind == FVariableWatchItem::EKind::StructMember)
		{
			// A member is part of its variable's value, not a watch entry of its own. Removing it
			// would otherwise drop the whole variable's value slot and leave the variable behind.
			continue;
		}

		if (Item->Kind == FVariableWatchItem::EKind::Group)
		{
			for (int32 VariableIndex = Variables.Num() - 1; VariableIndex >= 0; --VariableIndex)
			{
				const FItemPtr& Variable = Variables[VariableIndex];
				if (Variable->ParentGroup.Pin() == Item)
				{
					RemovedValueNames.Add(Variable->ValueName);
					if (Variable->bOverrideEnabled)
					{
						// Restores the variable before the row that described it goes away
						ClearOverrideOnTarget(Variable);
					}
					Variables.RemoveAt(VariableIndex);
				}
			}

			Groups.Remove(Item);
		}
		else
		{
			RemovedValueNames.Add(Item->ValueName);
			if (Item->bOverrideEnabled)
			{
				ClearOverrideOnTarget(Item);
			}
			Variables.Remove(Item);
		}
	}

	RemoveValueSlots(RemovedValueNames);
	RefreshTree();
	SaveState();
}

SVariableWatch::FItemPtr SVariableWatch::AddGroup(const FString& InPreferredName)
{
	const FItemPtr NewGroup = MakeShared<FVariableWatchItem>();
	NewGroup->Kind = FVariableWatchItem::EKind::Group;
	NewGroup->GroupName = MakeUniqueGroupName(InPreferredName);

	Groups.Add(NewGroup);

	RefreshTree();
	SaveState();

	return NewGroup;
}

void SVariableWatch::RenameGroup(const FItemPtr& InGroup, const FString& InNewName)
{
	const FString TrimmedName = InNewName.TrimStartAndEnd();
	if (!InGroup.IsValid() || TrimmedName.IsEmpty() || TrimmedName == InGroup->GroupName)
	{
		return;
	}

	InGroup->GroupName = MakeUniqueGroupName(TrimmedName);

	RefreshTree();
	SaveState();
}

void SVariableWatch::MoveVariableToGroup(const FItemPtr& InVariable, const FItemPtr& InGroup)
{
	if (!InVariable.IsValid() || InVariable->ParentGroup.Pin() == InGroup)
	{
		return;
	}

	InVariable->ParentGroup = InGroup;

	RefreshTree();
	SaveState();
}

void SVariableWatch::SetOverrideEnabled(const FItemPtr& InVariable, bool bInEnabled)
{
	if (!InVariable.IsValid() || InVariable->bOverrideEnabled == bInEnabled)
	{
		return;
	}

	if (bInEnabled)
	{
		SeedOverrideFromLiveValue(*InVariable);
	}

	InVariable->bOverrideEnabled = bInEnabled;

	if (bInEnabled)
	{
		PushOverridesToTarget();
	}
	else
	{
		// Has to be an explicit clear: dropping the row from the pushed set would leave the last
		// applied value sitting on the variable
		ClearOverrideOnTarget(InVariable);
	}

	SaveState();

	// The value column swaps which bag it edits and whether it is interactive, for the variable's
	// own row and for every struct member row reading its override state
	if (TreeView.IsValid())
	{
		TreeView->RebuildList();
	}
}

FString SVariableWatch::MakeUniqueGroupName(const FString& InPreferredName) const
{
	const bool bIsTaken = Groups.ContainsByPredicate([&InPreferredName](const FItemPtr& InGroup)
	{
		return InGroup->GroupName == InPreferredName;
	});

	if (!bIsTaken)
	{
		return InPreferredName;
	}

	for (int32 Suffix = 2; ; ++Suffix)
	{
		const FString Candidate = FString::Printf(TEXT("%s %d"), *InPreferredName, Suffix);
		const bool bCandidateTaken = Groups.ContainsByPredicate([&Candidate](const FItemPtr& InGroup)
		{
			return InGroup->GroupName == Candidate;
		});

		if (!bCandidateTaken)
		{
			return Candidate;
		}
	}
}

void SVariableWatch::AddValueSlot(const FVariableWatchItem& InItem)
{
	const FPropertyBagPropertyDesc Desc(InItem.ValueName, InItem.Type.GetContainerType(), InItem.Type.GetValueType(), InItem.Type.GetValueTypeObject());

	LiveValues->AddProperties({ Desc });
	OverrideValues->AddProperties({ Desc });

	RebuildValueGenerators();
}

void SVariableWatch::RemoveValueSlots(TConstArrayView<FName> InValueNames)
{
	if (InValueNames.IsEmpty())
	{
		return;
	}

	LiveValues->RemovePropertiesByName(InValueNames);
	OverrideValues->RemovePropertiesByName(InValueNames);

	RebuildValueGenerators();
}

void SVariableWatch::RebuildValueGenerators()
{
	LiveValueNodes.Reset();
	OverrideValueNodes.Reset();

	if (LiveValueGenerator.IsValid())
	{
		LiveValueGenerator->SetStructure(MakeShared<Private::FSharedPropertyBagDataProvider>(LiveValues));
		Private::CollectValueNodes(LiveValueGenerator->GetRootTreeNodes(), LiveValueNodes);
	}

	if (OverrideValueGenerator.IsValid())
	{
		OverrideValueGenerator->SetStructure(MakeShared<Private::FSharedPropertyBagDataProvider>(OverrideValues));
		Private::CollectValueNodes(OverrideValueGenerator->GetRootTreeNodes(), OverrideValueNodes);
	}

	// Struct member rows mirror the generated node tree, so they are only valid for the
	// generators that produced them
	RebuildStructMembers();

	// The generated nodes back every value widget, so existing rows now hold stale ones. A plain
	// refresh would keep those rows for items still in the list, leaving their handles reading a
	// destroyed node (shown as "Multiple Values"), so the rows have to be regenerated.
	if (TreeView.IsValid())
	{
		TreeView->RebuildList();
	}
}

TSharedPtr<IDetailTreeNode> SVariableWatch::ResolveValueNode(FName InValueName, TConstArrayView<int32> InNodePath, bool bOverride) const
{
	const TMap<FName, TSharedPtr<IDetailTreeNode>>& Nodes = bOverride ? OverrideValueNodes : LiveValueNodes;

	const TSharedPtr<IDetailTreeNode>* RootNode = Nodes.Find(InValueName);
	if (RootNode == nullptr || !RootNode->IsValid())
	{
		return nullptr;
	}

	TSharedPtr<IDetailTreeNode> Node = *RootNode;
	for (const int32 ChildIndex : InNodePath)
	{
		TArray<TSharedRef<IDetailTreeNode>> Children;
		Node->GetChildren(Children);
		if (!Children.IsValidIndex(ChildIndex))
		{
			// The layout changed under a path built from the previous generator
			return nullptr;
		}
		Node = Children[ChildIndex];
	}

	return Node;
}

FNodeWidgets SVariableWatch::GetValueNodeWidgets(FName InValueName, TConstArrayView<int32> InNodePath, bool bOverride) const
{
	const TSharedPtr<IDetailTreeNode> Node = ResolveValueNode(InValueName, InNodePath, bOverride);
	return Node.IsValid() ? Node->CreateNodeWidgets() : FNodeWidgets();
}

void SVariableWatch::RebuildStructMembers()
{
	// Mirrors what a Details Panel shows under a struct or container row. Built eagerly rather
	// than on expansion because STreeView decides whether to draw an expander from the child
	// list, and a watch list is small enough that the walk is not worth deferring.
	auto BuildMembers = [this](const FItemPtr& InVariable, const TSharedRef<IDetailTreeNode>& InNode, TArray<int32>& InOutPath, TArray<FItemPtr>& OutChildren, auto& InRecurse) -> void
	{
		TArray<TSharedRef<IDetailTreeNode>> Children;
		InNode->GetChildren(Children);

		for (int32 ChildIndex = 0; ChildIndex < Children.Num(); ++ChildIndex)
		{
			InOutPath.Push(ChildIndex);

			const FItemPtr MemberItem = MakeShared<FVariableWatchItem>();
			MemberItem->Kind = FVariableWatchItem::EKind::StructMember;
			MemberItem->ValueName = InVariable->ValueName;
			MemberItem->NodePath = InOutPath;
			MemberItem->OwningVariable = InVariable;

			InRecurse(InVariable, Children[ChildIndex], InOutPath, MemberItem->Children, InRecurse);

			OutChildren.Add(MemberItem);

			InOutPath.Pop();
		}
	};

	for (const FItemPtr& Variable : Variables)
	{
		Variable->Children.Reset();

		const TSharedPtr<IDetailTreeNode> RootNode = ResolveValueNode(Variable->ValueName, {}, /*bOverride*/false);
		if (!RootNode.IsValid())
		{
			continue;
		}

		TArray<int32> NodePath;
		BuildMembers(Variable, RootNode.ToSharedRef(), NodePath, Variable->Children, BuildMembers);
	}
}

void SVariableWatch::RefreshLiveValues()
{
	if (RefreshValuesFromTrace())
	{
		return;
	}

#if UAF_VARIABLE_OVERRIDES_ENABLED
	const UUAFComponent* DebugTarget = GetDebugTarget();

	const UPropertyBag* BagStruct = LiveValues->GetPropertyBagStruct();
	uint8* BagMemory = LiveValues->GetMutableValue().GetMemory();

	for (const FItemPtr& Variable : Variables)
	{
		if (DebugTarget == nullptr || BagStruct == nullptr || BagMemory == nullptr)
		{
			Variable->bValueResolved = false;
			continue;
		}

		const FPropertyBagPropertyDesc* Desc = BagStruct->FindPropertyDescByName(Variable->ValueName);
		if (Desc == nullptr || Desc->CachedProperty == nullptr)
		{
			Variable->bValueResolved = false;
			continue;
		}

		uint8* ValueMemory = Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(BagMemory);
		const TArrayView<uint8> Value(ValueMemory, Desc->CachedProperty->GetElementSize());

		Variable->bValueResolved = DebugTarget->DebugGetVariable(Variable->Variable, Variable->Type, Value) == EPropertyBagResult::Success;
	}
#else
	// The running system is only readable through the component's debug accessors, which are compiled out with tracing
	for (const FItemPtr& Variable : Variables)
	{
		Variable->bValueResolved = false;
	}
#endif
}

bool SVariableWatch::RefreshValuesFromTrace()
{
	IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger != nullptr ? RewindDebugger->GetAnalysisSession() : nullptr;
	if (AnalysisSession == nullptr || !RewindDebugger->IsRecording())
	{
		return false;
	}

	const TSharedPtr<IDebugObjectSelector> Selector = GetDebugObjectSelector();
	const uint64 TargetTraceId = Selector.IsValid() ? Selector->GetDebugObject().TraceId : 0;

	const UPropertyBag* BagStruct = LiveValues->GetPropertyBagStruct();
	uint8* BagMemory = LiveValues->GetMutableValue().GetMemory();

	TArray<FVariableWatchTraceReader::FRequest> Requests;
	TArray<FVariableWatchItem*> RequestItems;
	Requests.Reserve(Variables.Num());
	RequestItems.Reserve(Variables.Num());

	for (const FItemPtr& Variable : Variables)
	{
		Variable->bValueResolved = false;

		const FPropertyBagPropertyDesc* Desc = BagStruct != nullptr ? BagStruct->FindPropertyDescByName(Variable->ValueName) : nullptr;
		if (Desc == nullptr || Desc->CachedProperty == nullptr || BagMemory == nullptr)
		{
			continue;
		}

		FVariableWatchTraceReader::FRequest& Request = Requests.AddDefaulted_GetRef();
		Request.Variable = Variable->Variable;
		Request.Type = Variable->Type;
		Request.Scope = Variable->Scope;
		Request.DestinationProperty = Desc->CachedProperty;
		Request.DestinationMemory = Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(BagMemory);
		RequestItems.Add(Variable.Get());
	}

	TraceReader.Read(*AnalysisSession, RewindDebugger->CurrentTraceTime(), TargetTraceId, Requests);

	for (int32 RequestIndex = 0; RequestIndex < Requests.Num(); ++RequestIndex)
	{
		RequestItems[RequestIndex]->bValueResolved = Requests[RequestIndex].bResolved;
	}

	return true;
}

void SVariableWatch::SeedOverrideFromLiveValue(const FVariableWatchItem& InItem)
{
	// Enabling an override should hold the value the system already has, not snap it to a zeroed
	// default the user never asked for
	const TValueOrError<FString, EPropertyBagResult> LiveValue = LiveValues->GetValueSerializedString(InItem.ValueName);
	if (LiveValue.HasValue())
	{
		OverrideValues->SetValueSerializedString(InItem.ValueName, LiveValue.GetValue());
	}
}

void SVariableWatch::HandleOverrideValueChanged(const FPropertyChangedEvent& InPropertyChangedEvent)
{
	PushOverridesToTarget();
	SaveState();
}

FString SVariableWatch::MakeOverridePath(const FVariableWatchItem& InVariable)
{
	const UObject* SourceObject = InVariable.Variable.GetObject().Get();
	return SourceObject != nullptr
		? FString::Printf(TEXT("%s.%s"), *SourceObject->GetPathName(), *InVariable.Variable.GetName().ToString())
		: InVariable.Variable.GetName().ToString();
}

void SVariableWatch::PushOverridesToTarget()
{
#if UAF_VARIABLE_OVERRIDES_ENABLED
	UUAFComponent* DebugTarget = GetDebugTarget();
	if (DebugTarget == nullptr)
	{
		return;
	}

	// Only sets. Re-setting a live override replaces its value and keeps the captured
	// pre-override value intact; clearing is done per row as it is unticked or removed.
	bool bAnyPushed = false;
	for (const FItemPtr& Variable : Variables)
	{
		if (!Variable->bOverrideEnabled)
		{
			continue;
		}

		const TValueOrError<FString, EPropertyBagResult> Value = OverrideValues->GetValueSerializedString(Variable->ValueName);
		if (!Value.HasValue())
		{
			continue;
		}

		FString Error;
		if (DebugTarget->SetVariableOverride(MakeOverridePath(*Variable), Value.GetValue(), Error))
		{
			bAnyPushed = true;
		}
		else
		{
			// The variable may simply not resolve on this target's system, which the row already
			// reports as unavailable; a log line per keystroke would be noise
			Variable->bValueResolved = false;
		}
	}

	if (bAnyPushed)
	{
		RegisteredOverrideTarget = DebugTarget;
	}
#endif
}

void SVariableWatch::ClearOverrideOnTarget(const FItemPtr& InVariable)
{
#if UAF_VARIABLE_OVERRIDES_ENABLED
	if (!InVariable.IsValid())
	{
		return;
	}

	if (UUAFComponent* DebugTarget = GetDebugTarget())
	{
		// Restores the variable's pre-override value on the way out
		DebugTarget->ClearVariableOverride(MakeOverridePath(*InVariable));

		if (!DebugTarget->HasVariableOverrides())
		{
			RegisteredOverrideTarget = nullptr;
		}
	}
#endif
}

void SVariableWatch::ClearOverridesFromTarget()
{
#if UAF_VARIABLE_OVERRIDES_ENABLED
	// The component we last pushed to, which may no longer be the selected one, and the selected
	// one, which may have been pushed to by a previous session's restored state. Clearing is
	// idempotent, so covering both is cheaper than tracking which case applies.
	if (UUAFComponent* PreviousTarget = RegisteredOverrideTarget.Get())
	{
		PreviousTarget->ClearVariableOverrides();
	}

	if (UUAFComponent* DebugTarget = GetDebugTarget())
	{
		DebugTarget->ClearVariableOverrides();
	}

	RegisteredOverrideTarget = nullptr;
#endif
}

FSoftObjectPath SVariableWatch::GetWorkspacePath() const
{
	const TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditorPtr = WorkspaceEditor.Pin();
	if (!WorkspaceEditorPtr.IsValid())
	{
		return FSoftObjectPath();
	}

	return FSoftObjectPath(WorkspaceEditorPtr->GetWorkspaceAsset());
}

UUAFVariableWatchSettings* SVariableWatch::GetSettings()
{
	return GetMutableDefault<UUAFVariableWatchSettings>();
}

void SVariableWatch::SaveState() const
{
	if (bLoadingState)
	{
		return;
	}

	const FSoftObjectPath WorkspacePath = GetWorkspacePath();
	if (WorkspacePath.IsNull())
	{
		return;
	}

	FUAFVariableWatchWorkspaceState State;

	for (const FItemPtr& Group : Groups)
	{
		FUAFVariableWatchGroupState& GroupState = State.Groups.AddDefaulted_GetRef();
		GroupState.Name = Group->GroupName;
		GroupState.bExpanded = Group->bExpanded;
	}

	for (const FItemPtr& Variable : Variables)
	{
		FUAFVariableWatchEntryState& EntryState = State.Entries.AddDefaulted_GetRef();
		EntryState.OwnerPath = FSoftObjectPath(Variable->Variable.GetObject().Get());
		EntryState.VariableName = Variable->Variable.GetName();
		EntryState.VariableGuid = Variable->Variable.GetGuid();
		EntryState.Type = Variable->Type.ToString();
		EntryState.Scope = Variable->Scope;
		EntryState.bOverrideEnabled = Variable->bOverrideEnabled;

		if (const FItemPtr ParentGroup = Variable->ParentGroup.Pin())
		{
			EntryState.GroupName = ParentGroup->GroupName;
		}

		const TValueOrError<FString, EPropertyBagResult> OverrideValue = OverrideValues->GetValueSerializedString(Variable->ValueName);
		if (OverrideValue.HasValue())
		{
			EntryState.OverrideValue = OverrideValue.GetValue();
		}
	}

	GetSettings()->SetWorkspaceState(WorkspacePath, State);
}

void SVariableWatch::LoadState()
{
	const FSoftObjectPath WorkspacePath = GetWorkspacePath();
	if (WorkspacePath.IsNull())
	{
		return;
	}

	const FUAFVariableWatchWorkspaceState* State = GetSettings()->FindWorkspaceState(WorkspacePath);
	if (State == nullptr)
	{
		return;
	}

	TGuardValue<bool> LoadingGuard(bLoadingState, true);

	TMap<FString, FItemPtr> GroupsByName;
	for (const FUAFVariableWatchGroupState& GroupState : State->Groups)
	{
		const FItemPtr Group = AddGroup(GroupState.Name);
		Group->bExpanded = GroupState.bExpanded;
		GroupsByName.Add(Group->GroupName, Group);
	}

	for (const FUAFVariableWatchEntryState& EntryState : State->Entries)
	{
		const FAnimNextParamType Type = FAnimNextParamType::FromString(EntryState.Type);
		if (!Type.IsValid())
		{
			continue;
		}

		UObject* Owner = EntryState.OwnerPath.TryLoad();
		if (Owner == nullptr)
		{
			continue;
		}

		const FAnimNextVariableReference Variable = FAnimNextVariableReference::FromNameAndGuid(EntryState.VariableName, EntryState.VariableGuid, Owner);
		const FItemPtr* Group = GroupsByName.Find(EntryState.GroupName);

		const FItemPtr Item = AddVariable(Variable, Type, EntryState.Scope, Group != nullptr ? *Group : nullptr);
		if (!Item.IsValid())
		{
			continue;
		}

		if (!EntryState.OverrideValue.IsEmpty())
		{
			OverrideValues->SetValueSerializedString(Item->ValueName, EntryState.OverrideValue);
		}

		Item->bOverrideEnabled = EntryState.bOverrideEnabled;
	}

	RefreshTree();
	PushOverridesToTarget();
}

}

#undef LOCTEXT_NAMESPACE
