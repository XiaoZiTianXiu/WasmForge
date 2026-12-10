// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SBindWidgetView.h"
#include "WidgetBlueprint.h"
#include "WidgetBlueprintEditor.h"
#include "WidgetBlueprintEditorSubsystem.h"

#include "IDocumentation.h"
#include "Editor.h"
#include "Misc/Optional.h"
#include "SourceCodeNavigation.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateIconFinder.h"
#include "UObject/UnrealType.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/STreeView.h"


#define LOCTEXT_NAMESPACE "UMG.BindWidget"

void FBindWidgetCommands::RegisterCommands() 
{
	UI_COMMAND( GotoNativeVarDefinition, "Goto Code Definition", "Goto the native code definition of this variable", EUserInterfaceActionType::Button, FInputChord() );
}

namespace UE
{
namespace UMG
{
static FName Column_PropertyName = "PropertyName";
static FName Column_WidgetType = "WidgetType";
static FName Column_Optional = "Optional";


/** A row of the Bind Widgets tree: the Widget or Animation category, or one requirement under it. */
struct FBindWidgetListEntry
{
	/** Unset for the Widget and Animation category rows. */
	TOptional<FUMGBindWidgetRequirement> Requirement;
};

typedef TSharedPtr<FBindWidgetListEntry> FBindWidgetListEntryPtr;

/**
 *
 */
class SBindWidgetListRow : public SMultiColumnTableRow<FBindWidgetListEntryPtr>
{
public:
	SLATE_BEGIN_ARGS(SBindWidgetListRow) {}
		SLATE_ARGUMENT(FBindWidgetListEntryPtr, Entry)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const TSharedRef<STableViewBase>& OwnerTableView)
	{
		EntryPtr = Args._Entry;
		if (EntryPtr->Requirement.IsSet())
		{
			Property = FindFProperty<FObjectProperty>(EntryPtr->Requirement->DeclaringClass, EntryPtr->Requirement->PropertyName);
		}

		SMultiColumnTableRow<FBindWidgetListEntryPtr>::Construct(
			FSuperRowType::FArguments()
			.Padding(1.0f)
			.ShowSelection(EntryPtr->Requirement.IsSet())
			,
			OwnerTableView
		);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
	{
		if (EntryPtr->Requirement.IsSet())
		{
			const FUMGBindWidgetRequirement& Requirement = EntryPtr->Requirement.GetValue();
			if (ColumnName == Column_PropertyName)
			{
				return SNew(STextBlock)
					.Text(FText::FromName(Requirement.PropertyName))
					.Font(FAppStyle::Get().GetFontStyle(Requirement.bIsBound ? "SmallFontBold" : "SmallFont"))
					.ToolTipText(this, &SBindWidgetListRow::HandleGetTooltip);
					
			}
			if (ColumnName == Column_WidgetType)
			{
				const FSlateBrush* Icon = FSlateIconFinder::FindIconBrushForClass(Requirement.RequiredClass);
				return SNew(SHorizontalBox)
					.ToolTipText(this, &SBindWidgetListRow::HandleGetTooltip)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(4.f, 2.f)
					.VAlign(EVerticalAlignment::VAlign_Center)
					[
						SNew(SImage)
						.ColorAndOpacity(FSlateColor::UseForeground())
						.Image(Icon)
					]
					+ SHorizontalBox::Slot()
					.VAlign(EVerticalAlignment::VAlign_Center)
					[
						SNew(STextBlock)
						.Text(Requirement.RequiredClass->GetDisplayNameText())
					];
			}
			if (ColumnName == Column_Optional)
			{
				const FSlateBrush* Image = nullptr;
				FText Tooltip = FText::GetEmpty();
				if (Requirement.bIsBound && Requirement.bIsCorrectClass)
				{
					Image = FAppStyle::GetBrush("Icons.SuccessWithColor");
					Tooltip = LOCTEXT("BoundCorrectlyTooltip", "The widget is bound");
				}
				else if (Requirement.bIsBound) // is not of the correct class
				{
					Image = FAppStyle::GetBrush("Icons.ErrorWithColor");
					Tooltip = LOCTEXT("BoundWidgetWrongClassTooltip", "The bound widget is not of the correct type.");
				}
				else if (Requirement.bIsOptional) // is not of the correct class
				{
					Image = FAppStyle::GetBrush("Icons.FilledCircle");
					Tooltip = LOCTEXT("BoundOptionalTooltip", "The widget is not bound but it is optional.");
				}
				else
				{
					Image = FAppStyle::GetBrush("Icons.ErrorWithColor");
					Tooltip = LOCTEXT("BoundNoWidgetTooltip", "The widget is not bound.");
				}

				return SNew(SBox)
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					[
						SNew(SImage)
						.Image(Image)
					]
					.ToolTipText(Tooltip);
			}
		}

		return SNullWidget::NullWidget;
	}

	virtual FReply OnMouseButtonDoubleClick(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent) override
	{
		if (Property && FSourceCodeNavigation::CanNavigateToProperty(Property))
		{
			FSourceCodeNavigation::NavigateToProperty(Property);
			return FReply::Handled();
		}

		return FReply::Unhandled();
	}

private:
	FText HandleGetTooltip() const
	{
		return Property ? Property->GetToolTipText() : FText::GetEmpty();
	}

private:
	FBindWidgetListEntryPtr EntryPtr;

	/** The property the requirement comes from, for its tooltip and code navigation. */
	FObjectProperty* Property = nullptr;
};


/**
 *
 */
class SBindWidgetView : public STreeView<FBindWidgetListEntryPtr>
{
private:
	using Super = STreeView<FBindWidgetListEntryPtr>;

public:
	SLATE_BEGIN_ARGS(SBindWidgetView) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, TArray<FBindWidgetListEntryPtr> InSourceData)
	{
		AllSourceData = MoveTemp(InSourceData);
		CategorySourceData = { WidgetCategory, AnimationCategory };

		Super::Construct(Super::FArguments()
			.SelectionMode(ESelectionMode::Single)
			.OnGenerateRow(this, &SBindWidgetView::HandleGenerateRow)
			.OnGetChildren(this, &SBindWidgetView::HandleGetChildren)
			.OnContextMenuOpening(this, &SBindWidgetView::OnContextMenuOpening)
			.OnIsSelectableOrNavigable(this, &SBindWidgetView::OnIsSelectableOrNavigable)
			.TreeItemsSource(&CategorySourceData)
			.HeaderRow
			(
				SNew(SHeaderRow)
				+ SHeaderRow::Column(Column_WidgetType)
				.FillWidth(0.5f)
				.DefaultLabel(LOCTEXT("TypeHeaderName", "Type"))
				+ SHeaderRow::Column(Column_PropertyName)
				.FillWidth(0.5f)
				.DefaultLabel(LOCTEXT("PropertyNameHeaderName", "Property"))
				+ SHeaderRow::Column(Column_Optional)
				.FixedWidth(16.f)
				.DefaultLabel(FText())
			));

		CommandList = MakeShareable(new FUICommandList);
		CommandList->MapAction(FBindWidgetCommands::Get().GotoNativeVarDefinition,
			FExecuteAction::CreateSP(this, &SBindWidgetView::GotoNativeCodeVarDefinition),
			FCanExecuteAction(),
			FIsActionChecked());

		// Default to open
		for (const auto& Cat : CategorySourceData)
		{
			this->SetItemExpansion(Cat, true);
		}
	}

	void SetSourceData(TArray<FBindWidgetListEntryPtr> InSourceData)
	{
		AllSourceData = MoveTemp(InSourceData);
		RebuildList();
	}

private:
	TSharedRef<ITableRow> HandleGenerateRow(FBindWidgetListEntryPtr Entry, const TSharedRef<STableViewBase>& OwnerTable) const
	{
		if (!Entry->Requirement.IsSet())
		{
			return SNew(STableRow<FBindWidgetListEntryPtr>, OwnerTable)
				.Style(FAppStyle::Get(), "UMGEditor.PaletteHeader")
				.Padding(5.0f)
				.ShowSelection(false)
				[
					SNew(STextBlock)
					.TransformPolicy(ETextTransformPolicy::ToUpper)
					.Text(Entry == AnimationCategory ? LOCTEXT("Animation", "Animation") : LOCTEXT("Widget", "Widget"))
					.Font(FAppStyle::Get().GetFontStyle("SmallFontBold"))
				];
		}
		else
		{
			return SNew(SBindWidgetListRow, OwnerTable)
				.Entry(Entry);
		}
	}

	void HandleGetChildren(FBindWidgetListEntryPtr Parent, TArray<FBindWidgetListEntryPtr>& FilteredChildren)
	{
		if (!Parent->Requirement.IsSet())
		{
			const bool bIsAnimationCategory = Parent == AnimationCategory;
			for(const FBindWidgetListEntryPtr& Data : AllSourceData)
			{
				if (Data->Requirement.IsSet() && Data->Requirement->bIsAnimation == bIsAnimationCategory)
				{
					FilteredChildren.Add(Data);
				}
			}
		}
	}

	TSharedPtr<SWidget> OnContextMenuOpening()
	{
		const TArray<FBindWidgetListEntryPtr> CurSelectedItems = GetSelectedItems();
		if (CurSelectedItems.Num() != 1)
		{
			return TSharedPtr<SWidget>();
		}

		const bool bShouldCloseWindowAfterMenuSelection = true;
		FMenuBuilder MenuBuilder(bShouldCloseWindowAfterMenuSelection, CommandList);

		MenuBuilder.AddMenuEntry(FBindWidgetCommands::Get().GotoNativeVarDefinition);

		return MenuBuilder.MakeWidget();
	}

	bool OnIsSelectableOrNavigable(FBindWidgetListEntryPtr InItem) const
	{
		return InItem->Requirement.IsSet();
	}

	void GotoNativeCodeVarDefinition()
	{
		const TArray<FBindWidgetListEntryPtr> CurSelectedItems = GetSelectedItems();
		if (CurSelectedItems.Num() == 1 && CurSelectedItems[0]->Requirement.IsSet())
		{
			const FUMGBindWidgetRequirement& Requirement = CurSelectedItems[0]->Requirement.GetValue();
			FObjectProperty* Property = FindFProperty<FObjectProperty>(Requirement.DeclaringClass, Requirement.PropertyName);
			if (Property && FSourceCodeNavigation::CanNavigateToProperty(Property))
			{
				FSourceCodeNavigation::NavigateToProperty(Property);
			}
		}
	}
	
private:
	TArray<FBindWidgetListEntryPtr> AllSourceData;

	/** The category rows. The tree tells them apart by identity, since neither has a requirement. */
	FBindWidgetListEntryPtr WidgetCategory = MakeShared<FBindWidgetListEntry>();
	FBindWidgetListEntryPtr AnimationCategory = MakeShared<FBindWidgetListEntry>();

	TArray<FBindWidgetListEntryPtr> CategorySourceData;
	TSharedPtr<FUICommandList> CommandList;
};


TArray<FBindWidgetListEntryPtr> BuildSourceDataList(TSharedPtr<FWidgetBlueprintEditor> InBlueprintEditor)
{
	TArray<FBindWidgetListEntryPtr> Result;

	UWidgetBlueprint* WidgetBlueprint = CastChecked<UWidgetBlueprint>(InBlueprintEditor->GetBlueprintObj());
	for (const FUMGBindWidgetRequirement& Requirement : UWidgetBlueprintEditorSubsystem::Get()->GetBindWidgetRequirements(WidgetBlueprint))
	{
		TSharedRef<FBindWidgetListEntry> Ref = MakeShared<FBindWidgetListEntry>();
		Ref->Requirement = Requirement;
		Result.Add(MoveTemp(Ref));
	}

	return Result;
}


UWidgetBlueprint* GetWidgetBlueprint(TWeakPtr<FWidgetBlueprintEditor> InBlueprintEditor)
{
	if (TSharedPtr<FWidgetBlueprintEditor> Pin = InBlueprintEditor.Pin())
	{
		return CastChecked<UWidgetBlueprint>(Pin->GetBlueprintObj());
	}
	return nullptr;
}

} // namespace UMG
} // namespace UE


void SBindWidgetView::Construct(const FArguments& InArgs, TSharedPtr<FWidgetBlueprintEditor> InBlueprintEditor)
{
	BlueprintEditor = InBlueprintEditor;
	bRefreshRequested = false;

	// register for any objects replaced
	FCoreUObjectDelegates::OnObjectsReplaced.AddRaw(this, &SBindWidgetView::HandleObjectsReplaced);

	UWidgetBlueprint* Blueprint = CastChecked<UWidgetBlueprint>(InBlueprintEditor->GetBlueprintObj());
	Blueprint->OnChanged().AddRaw(this, &SBindWidgetView::HandleBlueprintChanged);
	Blueprint->OnCompiled().AddRaw(this, &SBindWidgetView::HandleBlueprintChanged);

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SBorder)
			.Padding(0)
			.BorderImage(FAppStyle::GetBrush("NoBrush"))
			[
				SAssignNew(ListView, UE::UMG::SBindWidgetView, UE::UMG::BuildSourceDataList(InBlueprintEditor))
			]
		]
	];
}


SBindWidgetView::~SBindWidgetView()
{
	if (UWidgetBlueprint* Blueprint = UE::UMG::GetWidgetBlueprint(BlueprintEditor))
	{
		Blueprint->OnChanged().RemoveAll(this);
		Blueprint->OnCompiled().RemoveAll(this);
	}

	FCoreUObjectDelegates::OnObjectsReplaced.RemoveAll(this);
}


void SBindWidgetView::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	if (bRefreshRequested)
	{
		TSharedPtr<UE::UMG::SBindWidgetView> ListViewPin = ListView.Pin();
		TSharedPtr<FWidgetBlueprintEditor> BlueprintEditorPin = BlueprintEditor.Pin();
		if (ListViewPin && BlueprintEditorPin)
		{
			ListViewPin->SetSourceData(UE::UMG::BuildSourceDataList(BlueprintEditorPin));
		}
		bRefreshRequested = false;
	}
}


void SBindWidgetView::HandleObjectsReplaced(const TMap<UObject*, UObject*>& ReplacementMap)
{
	if (!bRefreshRequested)
	{
		for (const auto& Entry : ReplacementMap)
		{
			if (Entry.Key->IsA<UVisual>())
			{
				bRefreshRequested = true;
			}
		}
	}
}


void SBindWidgetView::HandleBlueprintChanged(UBlueprint* InBlueprint)
{
	bRefreshRequested = true;
}

#undef LOCTEXT_NAMESPACE
