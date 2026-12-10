// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasSpatialAnnotationList.h"
#include "UnrealCanvasSpatialAnnotationComponent.h"
#include "UnrealCanvasSpatialAnnotationOps.h"
#include "UnrealCanvasSpatialAnnotationRegistry.h"
#include "UnrealCanvasSpatialAnnotationStyle.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/PrimitiveComponent.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Filters/SFilterSearchBox.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "LevelEditor.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"
#include "Misc/StringBuilder.h"
#include "Modules/ModuleManager.h"
#include "SceneOutlinerPublicTypes.h"
#include "ScopedTransaction.h"
#include "Selection.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "Templates/UnrealTemplate.h"
#include "Textures/SlateIcon.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasSpatialAnnotationList"

namespace
{
	/** ID of the nomad tab that hosts the list. */
	const FLazyName TabName("UnrealCanvasSpatialAnnotationList");

	/** Tab that hosts the list while it is open. */
	TWeakPtr<SDockTab> GOpenTab;

	// Column IDs
	const FLazyName ColumnObjectId("ObjectId");
	const FLazyName ColumnLabelVisibility("LabelVisibility");
	const FLazyName ColumnPrompt("Prompt");
	const FLazyName ColumnGroup("Group");
	const FLazyName ColumnKind("Kind");
	const FLazyName ColumnTarget("Target");
	const FLazyName ColumnLevel("Level");

	/** Config section and key, in the editor's per-project settings, of the columns the user hid. */
	const TCHAR* const HiddenColumnsSection = TEXT("UnrealCanvasSpatialAnnotationList");
	const TCHAR* const HiddenColumnsKey = TEXT("HiddenColumns");

	/** Returns the columns the user hid, as last saved. */
	TArray<FName> LoadHiddenColumns()
	{
		TArray<FString> Saved;
		if (GConfig)
		{
			GConfig->GetArray(HiddenColumnsSection, HiddenColumnsKey, Saved, GEditorPerProjectIni);
		}
		TArray<FName> Hidden;
		for (const FString& Column : Saved)
		{
			Hidden.Add(FName(*Column));
		}
		return Hidden;
	}

	/** Returns the name of the target actor or component, the locator while the target is unresolved, or empty text for a region. */
	FText GetTargetText(UUnrealCanvasSpatialAnnotationComponent& Annotation)
	{
		if (!Annotation.HasTarget())
		{
			return FText::GetEmpty();
		}
		UObject* Resolved = Annotation.GetResolvedTarget();
		if (const AActor* Actor = Cast<AActor>(Resolved))
		{
			return FText::FromString(Actor->GetActorNameOrLabel());
		}
		if (const UPrimitiveComponent* Component = Cast<UPrimitiveComponent>(Resolved))
		{
			const AActor* Owner = Component->GetOwner();
			return FText::Format(LOCTEXT("ComponentTarget", "{0} > {1}"),
				FText::FromString(Owner ? Owner->GetActorNameOrLabel() : FString()), FText::FromString(Component->GetName()));
		}
		TStringBuilder<256> Locator;
		Annotation.Target.ToString(Locator);
		return FText::Format(LOCTEXT("UnresolvedTarget", "Unresolved: {0}"), FText::FromStringView(Locator.ToView()));
	}

	/** Returns the short name of the level that holds the annotation's actor. */
	FText GetLevelText(const UUnrealCanvasSpatialAnnotationComponent& Annotation)
	{
		const AActor* Owner = Annotation.GetOwner();
		const ULevel* Level = Owner ? Owner->GetLevel() : nullptr;
		return Level ? FText::FromString(FPackageName::GetShortName(Level->GetPackage()->GetName())) : FText::GetEmpty();
	}

	/** Returns the text of a column, or empty text for a column without text. For the group column, this is the group name. */
	FText GetColumnText(UUnrealCanvasSpatialAnnotationComponent& Annotation, FName ColumnName)
	{
		if (ColumnName == ColumnObjectId)
		{
			return FText::AsNumber(Annotation.ObjectId, &FNumberFormattingOptions::DefaultNoGrouping());
		}
		if (ColumnName == ColumnPrompt)
		{
			return FText::FromString(Annotation.Prompt);
		}
		if (ColumnName == ColumnGroup)
		{
			return StaticEnum<EUnrealCanvasAnnotationGroup>()->GetDisplayNameTextByValue(static_cast<int64>(Annotation.Group));
		}
		if (ColumnName == ColumnKind)
		{
			return UnrealCanvasSpatialAnnotation::IsProxyAnnotation(&Annotation)
				? LOCTEXT("KindRegion", "Region")
				: LOCTEXT("KindActor", "Actor");
		}
		if (ColumnName == ColumnTarget)
		{
			return GetTargetText(Annotation);
		}
		if (ColumnName == ColumnLevel)
		{
			return GetLevelText(Annotation);
		}
		return FText::GetEmpty();
	}

	/** Returns -1, 0 or 1 when A is less than, equal to or greater than B. */
	int32 CompareNumbers(int32 A, int32 B)
	{
		return A < B ? -1 : (B < A ? 1 : 0);
	}

	/** Returns a negative number when A sorts before B in ColumnName, a positive one when it sorts after, and zero when they tie. */
	int32 CompareInColumn(UUnrealCanvasSpatialAnnotationComponent& A, UUnrealCanvasSpatialAnnotationComponent& B, FName ColumnName)
	{
		if (ColumnName == ColumnObjectId)
		{
			return CompareNumbers(A.ObjectId, B.ObjectId);
		}
		if (ColumnName == ColumnGroup)
		{
			return CompareNumbers(static_cast<int32>(A.Group), static_cast<int32>(B.Group));
		}
		return GetColumnText(A, ColumnName).CompareToCaseIgnored(GetColumnText(B, ColumnName));
	}

	/** Returns true if the annotation is in a level instance that is not being edited. The list leaves such annotations unchanged. */
	bool IsAnnotationReadOnly(const UUnrealCanvasSpatialAnnotationComponent& Annotation)
	{
		return UnrealCanvasSpatialAnnotation::IsInReadOnlyLevelInstance(Annotation.GetOwner());
	}

	/** Row of one annotation in the list. */
	class SAnnotationRow : public SMultiColumnTableRow<TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>>
	{
	public:
		SLATE_BEGIN_ARGS(SAnnotationRow) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTable, TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent> InAnnotation)
		{
			Annotation = InAnnotation;
			// Same look as the Scene Outliner, alternating rows included.
			FSuperRowType::Construct(FSuperRowType::FArguments()
				.Style(&FAppStyle::Get().GetWidgetStyle<FTableRowStyle>("SceneOutliner.TableViewRow")),
				InOwnerTable);
		}

		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
		{
			TSharedRef<SWidget> ContentWidget = ColumnName == ColumnGroup ? MakeGroupSwatch()
				: ColumnName == ColumnLabelVisibility ? MakeLabelVisibilityToggle()
				: ColumnName == ColumnPrompt ? MakePromptText()
				: MakeText(ColumnName);
			return SNew(SBox)
				.MinDesiredHeight(FSceneOutlinerDefaultTreeItemMetrics::RowHeight())
				.VAlign(VAlign_Center)
				.Padding(FMargin(4.f, 0.f))
				[
					ContentWidget
				];
		}

		/** Starts editing the prompt in place, as F2 does in the Scene Outliner. */
		void EnterPromptEditing()
		{
			if (PromptText.IsValid())
			{
				PromptText->EnterEditingMode();
			}
		}

	private:
		/** Makes the prompt text, which can be renamed in place. */
		TSharedRef<SWidget> MakePromptText()
		{
			return SAssignNew(PromptText, SInlineEditableTextBlock)
				.Text(this, &SAnnotationRow::GetCellText, FName(ColumnPrompt))
				.ToolTipText(this, &SAnnotationRow::GetPromptToolTip)
				.IsReadOnly(this, &SAnnotationRow::IsReadOnly)
				// Like the Outliner: a click on an already selected row renames instead of reselecting.
				.IsSelected(this, &SAnnotationRow::IsSelectedExclusively)
				.OnTextCommitted(this, &SAnnotationRow::HandlePromptCommitted);
		}

		/** Returns how to rename the prompt, or why it is read-only. */
		FText GetPromptToolTip() const
		{
			return IsReadOnly()
				? LOCTEXT("ReadOnlyPromptToolTip", "This annotation is in a level instance that is not being edited. Edit the level instance to rename it.")
				: LOCTEXT("PromptToolTip", "Click the prompt of a selected annotation, or press F2, to rename it.");
		}

		/** Sets the prompt in one undo step. */
		void HandlePromptCommitted(const FText& NewText, ETextCommit::Type CommitType)
		{
			UUnrealCanvasSpatialAnnotationComponent* AnnotationComponent = Annotation.Get();
			const FString NewPrompt = NewText.ToString();
			if (CommitType == ETextCommit::OnCleared || !AnnotationComponent || IsAnnotationReadOnly(*AnnotationComponent)
				|| NewPrompt.Equals(AnnotationComponent->Prompt, ESearchCase::CaseSensitive))
			{
				return;
			}
			UnrealCanvasSpatialAnnotation::EditAnnotation(AnnotationComponent, LOCTEXT("RenamePromptTx", "Rename Annotation Prompt"),
				[&NewPrompt](UUnrealCanvasSpatialAnnotationComponent& Edited)
				{
					Edited.Prompt = NewPrompt;
				});
		}

		/** Makes the eye button that shows or hides the annotation's viewport label, like the Scene Outliner's visibility column. */
		TSharedRef<SWidget> MakeLabelVisibilityToggle()
		{
			return SAssignNew(LabelVisibilityButton, SButton)
				.ButtonStyle(FAppStyle::Get(), "NoBorder")
				.ContentPadding(0.f)
				.ToolTipText(LOCTEXT("LabelVisibilityToolTip", "Shows or hides the annotation's label in the viewport. On a selected annotation, applies to every selected annotation."))
				.IsEnabled(this, &SAnnotationRow::IsEditable)
				.OnClicked(this, &SAnnotationRow::HandleLabelVisibilityClicked)
				[
					SNew(SImage)
					.Image(this, &SAnnotationRow::GetLabelVisibilityBrush)
					.ColorAndOpacity(this, &SAnnotationRow::GetLabelVisibilityColor)
				];
		}

		/** Returns true if the annotation is gone, or is in a level instance that is not being edited. */
		bool IsReadOnly() const
		{
			const UUnrealCanvasSpatialAnnotationComponent* Resolved = Annotation.Get();
			return !Resolved || IsAnnotationReadOnly(*Resolved);
		}

		/** Returns true if the row may change the annotation. */
		bool IsEditable() const
		{
			return !IsReadOnly();
		}

		/** Returns true if the annotation shows its viewport label. */
		bool IsLabelShown() const
		{
			const UUnrealCanvasSpatialAnnotationComponent* Resolved = Annotation.Get();
			return Resolved && Resolved->bShowLabel;
		}

		/** Returns the open or closed eye, highlighted while the button is hovered. */
		const FSlateBrush* GetLabelVisibilityBrush() const
		{
			const bool bHovered = LabelVisibilityButton.IsValid() && LabelVisibilityButton->IsHovered();
			if (IsLabelShown())
			{
				return FAppStyle::Get().GetBrush(bHovered ? "Level.VisibleHighlightIcon16x" : "Level.VisibleIcon16x");
			}
			return FAppStyle::Get().GetBrush(bHovered ? "Level.NotVisibleHighlightIcon16x" : "Level.NotVisibleIcon16x");
		}

		/** Returns the eye color. As in the Scene Outliner, the open eye shows only on a hovered or selected row. */
		FSlateColor GetLabelVisibilityColor() const
		{
			const bool bSelected = IsSelected();
			if (IsLabelShown() && !IsHovered() && !bSelected)
			{
				return FLinearColor::Transparent;
			}
			if (LabelVisibilityButton.IsValid() && LabelVisibilityButton->IsHovered() && !bSelected)
			{
				return FAppStyle::Get().GetSlateColor("Colors.ForegroundHover");
			}
			return FSlateColor::UseForeground();
		}

		/**
		 * Toggles the label. As in the Scene Outliner, a click on a selected row applies to every selected row.
		 * Skips annotations in a level instance that is not being edited.
		 */
		FReply HandleLabelVisibilityClicked()
		{
			UUnrealCanvasSpatialAnnotationComponent* Clicked = Annotation.Get();
			if (!Clicked || IsAnnotationReadOnly(*Clicked))
			{
				return FReply::Handled();
			}
			const bool bShowLabel = !Clicked->bShowLabel;

			TArray<UUnrealCanvasSpatialAnnotationComponent*> Annotations;
			const TSharedPtr<ITypedTableView<TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>>> OwnerTable = OwnerTablePtr.Pin();
			if (IsSelected() && OwnerTable.IsValid())
			{
				for (const TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>& Item : OwnerTable->GetSelectedItems())
				{
					UUnrealCanvasSpatialAnnotationComponent* Selected = Item.Get();
					if (Selected && !IsAnnotationReadOnly(*Selected))
					{
						Annotations.Add(Selected);
					}
				}
			}
			else
			{
				Annotations.Add(Clicked);
			}

			const FText TransactionLabel = LOCTEXT("SetLabelVisibilityTx", "Set Annotation Label Visibility");
			const FScopedTransaction Transaction(TransactionLabel);
			for (UUnrealCanvasSpatialAnnotationComponent* Edited : Annotations)
			{
				if (Edited->bShowLabel != bShowLabel)
				{
					UnrealCanvasSpatialAnnotation::EditAnnotation(Edited, TransactionLabel,
						[bShowLabel](UUnrealCanvasSpatialAnnotationComponent& EditedAnnotation)
						{
							EditedAnnotation.bShowLabel = bShowLabel;
						});
				}
			}
			return FReply::Handled();
		}

		/** Makes the swatch of the group color, with the group name as tooltip. */
		TSharedRef<SWidget> MakeGroupSwatch()
		{
			static const FSlateRoundedBoxBrush SwatchBrush(FLinearColor::White, 3.f);
			return SNew(SBox)
				.WidthOverride(14.f)
				.HeightOverride(14.f)
				.ToolTipText(this, &SAnnotationRow::GetCellText, FName(ColumnGroup))
				[
					SNew(SImage)
					.Image(&SwatchBrush)
					.ColorAndOpacity(this, &SAnnotationRow::GetGroupColor)
				];
		}

		/** Returns the group color, or transparent once the annotation is gone. */
		FSlateColor GetGroupColor() const
		{
			const UUnrealCanvasSpatialAnnotationComponent* Resolved = Annotation.Get();
			return FSlateColor(Resolved ? UnrealCanvasAnnotationGroups::GroupColorLinear(Resolved->Group) : FLinearColor::Transparent);
		}

		/** Makes the text of a column, dimmed for an unresolved target. */
		TSharedRef<SWidget> MakeText(FName ColumnName)
		{
			return SNew(STextBlock)
				.Text(this, &SAnnotationRow::GetCellText, ColumnName)
				.ColorAndOpacity(this, &SAnnotationRow::GetCellColor, ColumnName);
		}

		/** Returns the text of the column, or empty text once the annotation is gone. */
		FText GetCellText(FName ColumnName) const
		{
			UUnrealCanvasSpatialAnnotationComponent* Resolved = Annotation.Get();
			return Resolved ? GetColumnText(*Resolved, ColumnName) : FText::GetEmpty();
		}

		/** Returns the dimmed color for an unresolved target, and the normal color for the other cells. */
		FSlateColor GetCellColor(FName ColumnName) const
		{
			UUnrealCanvasSpatialAnnotationComponent* Resolved = Annotation.Get();
			const bool bUnresolved = ColumnName == ColumnTarget && Resolved && Resolved->HasTarget() && !Resolved->GetResolvedTarget();
			return bUnresolved ? FSlateColor::UseSubduedForeground() : FSlateColor::UseForeground();
		}

		/** Annotation the row shows. */
		TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Annotation;

		/** Prompt text, which F2 puts in editing mode. */
		TSharedPtr<SInlineEditableTextBlock> PromptText;

		/** Eye button, checked for hover. */
		TSharedPtr<SButton> LabelVisibilityButton;
	};
}

void SUnrealCanvasSpatialAnnotationList::RegisterTabSpawner()
{
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabName, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
		{
			const TSharedRef<SDockTab> Tab = SNew(SDockTab)
				.TabRole(ETabRole::NomadTab)
				.OnTabClosed_Lambda([](TSharedRef<SDockTab>)
					{
						GOpenTab.Reset();
					})
				[
					SNew(SUnrealCanvasSpatialAnnotationList)
				];
			GOpenTab = Tab;
			return Tab;
		}))
		.SetDisplayName(LOCTEXT("TabTitle", "Annotations"))
		.SetTooltipText(LOCTEXT("TabToolTip", "Lists every 3D annotation in the level. Annotation actors are not shown in the Outliner."))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetLevelEditorCategory())
		.SetIcon(FSlateIcon(FUnrealCanvasSpatialAnnotationStyle::Get().GetStyleSetName(), "UnrealCanvasSpatialAnnotation.Mode"));
}

void SUnrealCanvasSpatialAnnotationList::UnregisterTabSpawner()
{
	if (FSlateApplication::IsInitialized())
	{
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
	}
}

bool SUnrealCanvasSpatialAnnotationList::IsTabOpen()
{
	return GOpenTab.IsValid();
}

void SUnrealCanvasSpatialAnnotationList::ToggleTab()
{
	if (const TSharedPtr<SDockTab> Tab = GOpenTab.Pin())
	{
		if (Tab->IsForeground())
		{
			Tab->RequestCloseTab();
		}
		else
		{
			Tab->DrawAttention();
		}
		return;
	}

	// The Level Editor reopens the tab where it was last docked in it. Otherwise it passes the tab to the global manager.
	TSharedRef<FTabManager> TabManager = FGlobalTabmanager::Get();
	if (const FLevelEditorModule* LevelEditor = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor"))
	{
		if (const TSharedPtr<FTabManager> LevelEditorTabManager = LevelEditor->GetLevelEditorTabManager())
		{
			TabManager = LevelEditorTabManager.ToSharedRef();
		}
	}
	TabManager->TryInvokeTab(FTabId(TabName));
}

void SUnrealCanvasSpatialAnnotationList::Construct(const FArguments& InArgs)
{
	SortColumn = ColumnObjectId;

	const auto MakeColumn = [this](FName ColumnName, const FText& Label)
	{
		return SHeaderRow::Column(ColumnName)
			.DefaultLabel(Label)
			.SortMode(this, &SUnrealCanvasSpatialAnnotationList::GetColumnSortMode, ColumnName)
			.OnSort(this, &SUnrealCanvasSpatialAnnotationList::HandleSortModeChanged);
	};

	// Laid out like SSceneOutliner, so the two line up row for row when docked side by side.
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			[
				SNew(SFilterSearchBox)
				.HintText(LOCTEXT("FilterHint", "Search..."))
				.ToolTipText(LOCTEXT("FilterToolTip", "Shows only the annotations whose prompt or target contains this text."))
				.OnTextChanged_Lambda([this](const FText& InText)
					{
						FilterText = InText.ToString();
						RequestRefresh();
					})
				.DelayChangeNotificationsWhileTyping(true)
				.DelayChangeNotificationsWhileTypingSeconds(0.2f)
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::Get().GetBrush("Brushes.Recessed"))
			]
			+ SOverlay::Slot()
			[
				SAssignNew(ListView, SListView<TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>>)
				.ListItemsSource(&Items)
				.SelectionMode(ESelectionMode::Multi)
				.OnGenerateRow(this, &SUnrealCanvasSpatialAnnotationList::GenerateRow)
				.OnSelectionChanged(this, &SUnrealCanvasSpatialAnnotationList::HandleListSelectionChanged)
				.OnMouseButtonDoubleClick(this, &SUnrealCanvasSpatialAnnotationList::HandleRowDoubleClicked)
				.HeaderRow
				(
					SAssignNew(HeaderRowWidget, SHeaderRow)
					.CanSelectGeneratedColumn(true)
					.HiddenColumnsList(LoadHiddenColumns())
					.OnHiddenColumnsListChanged(this, &SUnrealCanvasSpatialAnnotationList::SaveHiddenColumns)
					+ MakeColumn(ColumnObjectId, LOCTEXT("ColumnObjectId", "#")).FixedWidth(48.f)
					+ SHeaderRow::Column(ColumnLabelVisibility)
						.DefaultLabel(LOCTEXT("ColumnLabelVisibility", "Label Visibility"))
						.DefaultTooltip(LOCTEXT("ColumnLabelVisibility", "Label Visibility"))
						.FixedWidth(24.f)
						.HAlignHeader(HAlign_Left)
						.VAlignHeader(VAlign_Center)
						.HAlignCell(HAlign_Center)
						.VAlignCell(VAlign_Center)
						.HeaderContentPadding(FMargin(4.f, 0.f, 0.f, 0.f))
						[
							SNew(SImage)
							.ColorAndOpacity(FSlateColor::UseForeground())
							.Image(FUnrealCanvasSpatialAnnotationStyle::Get().GetBrush("UnrealCanvasSpatialAnnotation.LabelVisibility"))
						]
					// The prompt names the row, so it stays, as the Scene Outliner keeps its item label.
					+ MakeColumn(ColumnPrompt, LOCTEXT("ColumnPrompt", "Prompt")).FillWidth(0.35f).ShouldGenerateWidget(true)
					+ MakeColumn(ColumnGroup, LOCTEXT("ColumnGroup", "Group")).FixedWidth(52.f).HAlignHeader(HAlign_Center).HAlignCell(HAlign_Center)
					+ MakeColumn(ColumnKind, LOCTEXT("ColumnKind", "Kind")).FixedWidth(64.f)
					+ MakeColumn(ColumnTarget, LOCTEXT("ColumnTarget", "Target")).FillWidth(0.35f)
					+ MakeColumn(ColumnLevel, LOCTEXT("ColumnLevel", "Level")).FillWidth(0.3f)
				)
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("Brushes.Header"))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			.Padding(FMargin(14.f, 9.f))
			[
				SNew(STextBlock)
				.Text(this, &SUnrealCanvasSpatialAnnotationList::GetCountText)
				.ColorAndOpacity(this, &SUnrealCanvasSpatialAnnotationList::GetCountColor)
			]
		]
	];

	AnnotationsChangedHandle = UUnrealCanvasSpatialAnnotationRegistry::OnAnnotationsChanged().AddSP(this, &SUnrealCanvasSpatialAnnotationList::HandleAnnotationsChanged);
	EditorSelectionChangedHandle = USelection::SelectionChangedEvent.AddSP(this, &SUnrealCanvasSpatialAnnotationList::HandleEditorSelectionChanged);
	ObjectModifiedHandle = FCoreUObjectDelegates::OnObjectModified.AddSP(this, &SUnrealCanvasSpatialAnnotationList::HandleObjectModified);
	PostUndoRedoHandle = FEditorDelegates::PostUndoRedo.AddSP(this, &SUnrealCanvasSpatialAnnotationList::RequestRefresh);

	Refresh();
}

SUnrealCanvasSpatialAnnotationList::~SUnrealCanvasSpatialAnnotationList()
{
	UUnrealCanvasSpatialAnnotationRegistry::OnAnnotationsChanged().Remove(AnnotationsChangedHandle);
	USelection::SelectionChangedEvent.Remove(EditorSelectionChangedHandle);
	FCoreUObjectDelegates::OnObjectModified.Remove(ObjectModifiedHandle);
	FEditorDelegates::PostUndoRedo.Remove(PostUndoRedoHandle);
}

void SUnrealCanvasSpatialAnnotationList::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (bRefreshPending)
	{
		Refresh();
	}
}

FReply SUnrealCanvasSpatialAnnotationList::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::F2 && ListView->GetNumItemsSelected() == 1)
	{
		const TSharedPtr<ITableRow> Row = ListView->WidgetFromItem(ListView->GetSelectedItems()[0]);
		if (Row.IsValid())
		{
			StaticCastSharedPtr<SAnnotationRow>(Row)->EnterPromptEditing();
			return FReply::Handled();
		}
	}

	if (InKeyEvent.GetKey() == EKeys::Delete && ListView->GetNumItemsSelected() > 0)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> Selected = GetSelectedAnnotations();
		Selected.RemoveAll([](const UUnrealCanvasSpatialAnnotationComponent* Annotation)
			{
				return IsAnnotationReadOnly(*Annotation);
			});
		if (!Selected.IsEmpty())
		{
			const FScopedTransaction Transaction(LOCTEXT("RemoveAnnotationsTx", "Remove Unreal Canvas Annotations"));
			for (UUnrealCanvasSpatialAnnotationComponent* Annotation : Selected)
			{
				UnrealCanvasSpatialAnnotation::RemoveAnnotation(Annotation);
			}
			if (GEditor)
			{
				GEditor->NoteSelectionChange();
			}
		}
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

bool SUnrealCanvasSpatialAnnotationList::SupportsKeyboardFocus() const
{
	return true;
}

void SUnrealCanvasSpatialAnnotationList::RequestRefresh()
{
	bRefreshPending = true;
}

void SUnrealCanvasSpatialAnnotationList::Refresh()
{
	bRefreshPending = false;

	TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
	UnrealCanvasSpatialAnnotation::CollectAnnotations(UnrealCanvasSpatialAnnotation::GetEditorWorld(), All);
	NumAnnotations = All.Num();

	TargetActors.Reset();
	// The list view keys its rows by annotation, so each listed annotation keeps its row and a rename in progress.
	Items.Reset(All.Num());

	for (UUnrealCanvasSpatialAnnotationComponent* Annotation : All)
	{
		if (!Annotation)
		{
			continue;
		}

		if (AActor* TargetActor = Annotation->HasTarget() ? Annotation->GetResolvedTargetActor() : nullptr)
		{
			TargetActors.Add(TargetActor);
		}

		if (PassesFilter(Annotation))
		{
			Items.Add(Annotation);
		}
	}

	SortItems();
	SelectRowsFromEditor();
}

void SUnrealCanvasSpatialAnnotationList::SortItems()
{
	const FName Column = SortColumn;
	const bool bAscending = SortMode != EColumnSortMode::Descending;

	Items.StableSort([Column, bAscending](
		const TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>& A,
		const TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>& B)
		{
			UUnrealCanvasSpatialAnnotationComponent* AnnotationA = A.Get();
			UUnrealCanvasSpatialAnnotationComponent* AnnotationB = B.Get();
			if (!AnnotationA || !AnnotationB)
			{
				return AnnotationA != nullptr;
			}
			int32 Order = CompareInColumn(*AnnotationA, *AnnotationB, Column);
			// Ties keep a fixed order, so equal rows do not swap places on refresh.
			if (Order == 0)
			{
				Order = CompareNumbers(AnnotationA->ObjectId, AnnotationB->ObjectId);
			}
			return bAscending ? Order < 0 : Order > 0;
		});

	ListView->RequestListRefresh();
}

bool SUnrealCanvasSpatialAnnotationList::PassesFilter(UUnrealCanvasSpatialAnnotationComponent* Annotation) const
{
	return FilterText.IsEmpty()
		|| Annotation->Prompt.Contains(FilterText)
		|| GetTargetText(*Annotation).ToString().Contains(FilterText);
}

TSharedRef<ITableRow> SUnrealCanvasSpatialAnnotationList::GenerateRow(TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Item,
	const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(SAnnotationRow, OwnerTable, Item);
}

EColumnSortMode::Type SUnrealCanvasSpatialAnnotationList::GetColumnSortMode(FName ColumnName) const
{
	return SortColumn == ColumnName ? SortMode : EColumnSortMode::None;
}

void SUnrealCanvasSpatialAnnotationList::HandleSortModeChanged(EColumnSortPriority::Type /*Priority*/, const FName& ColumnName, EColumnSortMode::Type NewSortMode)
{
	SortColumn = ColumnName;
	SortMode = NewSortMode;
	SortItems();
}

void SUnrealCanvasSpatialAnnotationList::SaveHiddenColumns()
{
	if (!HeaderRowWidget || !GConfig)
	{
		return;
	}
	TArray<FString> Hidden;
	for (const FName Column : HeaderRowWidget->GetHiddenColumnIds())
	{
		Hidden.Add(Column.ToString());
	}
	GConfig->SetArray(HiddenColumnsSection, HiddenColumnsKey, Hidden, GEditorPerProjectIni);
}

void SUnrealCanvasSpatialAnnotationList::HandleListSelectionChanged(TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Item,
	ESelectInfo::Type SelectInfo)
{
	// SelectRowsFromEditor changes the rows with Direct, so its changes stop here.
	if (SelectInfo == ESelectInfo::Direct)
	{
		return;
	}

	TGuardValue<bool> Guard(bSyncingSelection, true);
	UnrealCanvasSpatialAnnotation::SelectAnnotations(GetSelectedAnnotations());
	SelectRowsFromEditor();
}

void SUnrealCanvasSpatialAnnotationList::HandleRowDoubleClicked(TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Item)
{
	UUnrealCanvasSpatialAnnotationComponent* Annotation = Item.Get();
	if (!Annotation || !GEditor)
	{
		return;
	}
	if (AActor* FocusActor = Annotation->HasTarget() ? Annotation->GetResolvedTargetActor() : Annotation->GetOwner())
	{
		GEditor->MoveViewportCamerasToActor(*FocusActor, /*bActiveViewportOnly*/ false);
	}
}

void SUnrealCanvasSpatialAnnotationList::HandleEditorSelectionChanged(UObject* /*Object*/)
{
	if (!bSyncingSelection)
	{
		SelectRowsFromEditor();
	}
}

void SUnrealCanvasSpatialAnnotationList::HandleObjectModified(UObject* Object)
{
	if (bRefreshPending || !Object)
	{
		return;
	}

	const AActor* Actor = Cast<AActor>(Object);
	const bool bAffectsList = Object->IsA<UUnrealCanvasSpatialAnnotationComponent>()
		|| UnrealCanvasSpatialAnnotation::IsAnnotationActor(Actor)
		|| (Actor && TargetActors.Contains(Actor));

	if (bAffectsList && Object->GetWorld() == UnrealCanvasSpatialAnnotation::GetEditorWorld())
	{
		RequestRefresh();
	}
}

void SUnrealCanvasSpatialAnnotationList::HandleAnnotationsChanged(UWorld* World)
{
	// Only play worlds are skipped, so a map change still refreshes the list.
	if (World && World->IsGameWorld())
	{
		return;
	}
	RequestRefresh();
}

void SUnrealCanvasSpatialAnnotationList::SelectRowsFromEditor()
{
	USelection* const Selection = GEditor ? GEditor->GetSelectedActors() : nullptr;
	const AActor* const LastSelectedActor = Selection ? Selection->GetBottom<AActor>() : nullptr;

	TArray<TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>> SelectedItems;
	TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent> RangeStartItem;

	for (const TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>& Item : Items)
	{
		const UUnrealCanvasSpatialAnnotationComponent* Annotation = Item.Get();
		const AActor* Owner = Annotation ? Annotation->GetOwner() : nullptr;
		if (Owner && Owner->IsSelected())
		{
			SelectedItems.Add(Item);
			if (!RangeStartItem.IsValid() || Owner == LastSelectedActor)
			{
				RangeStartItem = Item;
			}
		}
	}

	// Rows that already match are left alone, so a refresh keeps the scroll position and the shift+click start.
	bool bMatches = ListView->GetNumItemsSelected() == SelectedItems.Num();
	for (int32 Index = 0; bMatches && Index < SelectedItems.Num(); ++Index)
	{
		bMatches = ListView->IsItemSelected(SelectedItems[Index]);
	}

	if (bMatches)
	{
		return;
	}

	ListView->ClearSelection();
	ListView->SetItemSelection(SelectedItems, true, ESelectInfo::Direct);

	if (RangeStartItem.IsValid())
	{
		// SetItemSelection moves the shift+click start only for a user change, and this change comes from the editor.
		ListView->Private_SetItemSelection(RangeStartItem, true, /*bWasUserDirected*/ true);
		ListView->RequestScrollIntoView(RangeStartItem);
	}
}

FText SUnrealCanvasSpatialAnnotationList::GetCountText() const
{
	// Same wording as the Scene Outliner's actor count.
	const int32 NumSelected = ListView.IsValid() ? ListView->GetNumItemsSelected() : 0;
	FFormatNamedArguments Args;
	Args.Add(TEXT("Shown"), Items.Num());
	Args.Add(TEXT("Total"), NumAnnotations);
	Args.Add(TEXT("Selected"), NumSelected);
	if (FilterText.IsEmpty())
	{
		return NumSelected == 0
			? FText::Format(LOCTEXT("CountAll", "{Total} {Total}|plural(one=annotation,other=annotations)"), Args)
			: FText::Format(LOCTEXT("CountAllSelected", "{Total} {Total}|plural(one=annotation,other=annotations) ({Selected} selected)"), Args);
	}

	if (Items.IsEmpty())
	{
		return FText::Format(LOCTEXT("CountNoMatch", "No matching annotations ({Total} total)"), Args);
	}

	return NumSelected == 0
		? FText::Format(LOCTEXT("CountSome", "Showing {Shown} of {Total} {Total}|plural(one=annotation,other=annotations)"), Args)
		: FText::Format(LOCTEXT("CountSomeSelected", "Showing {Shown} of {Total} {Total}|plural(one=annotation,other=annotations) ({Selected} selected)"), Args);
}

FSlateColor SUnrealCanvasSpatialAnnotationList::GetCountColor() const
{
	if (FilterText.IsEmpty())
	{
		return FSlateColor::UseForeground();
	}
	return FAppStyle::Get().GetSlateColor(Items.IsEmpty() ? "Colors.AccentRed" : "Colors.AccentGreen");
}

TArray<UUnrealCanvasSpatialAnnotationComponent*> SUnrealCanvasSpatialAnnotationList::GetSelectedAnnotations() const
{
	TArray<UUnrealCanvasSpatialAnnotationComponent*> Selected;
	for (const TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>& Item : ListView->GetSelectedItems())
	{
		if (UUnrealCanvasSpatialAnnotationComponent* Annotation = Item.Get())
		{
			Selected.Add(Annotation);
		}
	}
	return Selected;
}

#undef LOCTEXT_NAMESPACE
