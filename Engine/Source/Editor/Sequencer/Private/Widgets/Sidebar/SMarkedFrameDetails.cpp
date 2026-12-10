// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/Sidebar/SMarkedFrameDetails.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Framework/Application/SlateApplication.h"
#include "IDetailPropertyRow.h"
#include "IStructureDetailsView.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "MVVM/Selection/Selection.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Sequencer.h"
#include "SequencerMarkedFrameHelper.h"
#include "Styling/AppStyle.h"
#include "Templates/Function.h"
#include "UObject/StructOnScope.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Colors/SColorPicker.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SMarkedFrameDetails"

namespace UE::Sequencer::Private
{

static FFrameNumber RoundToFrame(const double InValue)
{
	return FFrameNumber(static_cast<int32>(FMath::RoundToInt(InValue)));
}

#if WITH_EDITORONLY_DATA
static const FLinearColor& GetDefaultCustomColor()
{
	static const FLinearColor DefaultCustomColor = FMovieSceneMarkedFrame().CustomColor;
	return DefaultCustomColor;
}
#endif

} // namespace UE::Sequencer::Private

namespace UE::Sequencer
{

SMarkedFrameDetails::FMarkedFrameRootDetailsCustomization::FMarkedFrameRootDetailsCustomization(const TSharedRef<SMarkedFrameDetails>& InOwner)
	: WeakOwner(InOwner)
{
}

void SMarkedFrameDetails::FMarkedFrameRootDetailsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	if (const TSharedPtr<SMarkedFrameDetails> Owner = WeakOwner.Pin())
	{
		Owner->CustomizeMarkedFrameDetails(DetailBuilder);
	}
}

void SMarkedFrameDetails::Construct(const FArguments& InArgs, const int32 InMarkedFrameIndex, const TWeakPtr<FSequencer>& InWeakSequencer)
{
	Layout = InArgs._Layout;
	OnMarkedFrameRemovedDelegate = InArgs._OnMarkedFrameRemoved;
	OnTextCommittedViaEnter = InArgs._OnTextCommittedViaEnter;
	OnFrameCommittedViaEnter = InArgs._OnFrameCommittedViaEnter;
	WeakSequencer = InWeakSequencer;
	MarkedFrameIndex = InMarkedFrameIndex;

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	NumericTypeInterface = Sequencer->GetNumericTypeInterface();

	const UMovieSceneSequence* const FocusedMovieSceneSequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!FocusedMovieSceneSequence)
	{
		return;
	}

	UMovieScene* const FocusedMovieScene = FocusedMovieSceneSequence->GetMovieScene();
	if (!FocusedMovieScene)
	{
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = FocusedMovieScene->GetMarkedFrames();
	if (!MarkedFrames.IsValidIndex(InMarkedFrameIndex))
	{
		return;
	}

	const FMovieSceneMarkedFrame& SeedMarkedFrame = MarkedFrames[InMarkedFrameIndex];
	WeakMovieSceneToModify = FocusedMovieScene;
	LastMarkedFrameCount = MarkedFrames.Num();

	bIsRange = SeedMarkedFrame.IsRange();

	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.bAllowSearch = false;
	DetailsViewArgs.bShowScrollBar = false;
	// Show the collapsible category header in the sidebar. Hide it for the compact pop-out dialog.
	DetailsViewArgs.bShowHeaders = (Layout == EMarkedFrameDetailsLayout::Sidebar);
	DetailsViewArgs.ColumnWidth = 0.5f; // Value-column fraction. Lower it to give the label column more room.
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	// Property-grid edits write back to the MovieScene through the notify hook
	DetailsViewArgs.NotifyHook = this;

	FStructureDetailsViewArgs StructureDetailsViewArgs;
	StructureDetailsViewArgs.bShowObjects = true;
	StructureDetailsViewArgs.bShowAssets = true;
	StructureDetailsViewArgs.bShowClasses = true;
	StructureDetailsViewArgs.bShowInterfaces = true;

	const FText DisplayName = bIsRange ? LOCTEXT("MarkRangeHeader", "Mark Range") : LOCTEXT("MarkHeader", "Mark");

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	DetailsView = PropertyEditorModule.CreateStructureDetailView(DetailsViewArgs, StructureDetailsViewArgs, nullptr, DisplayName);
	if (IDetailsView* const DetailsViewInterface = DetailsView->GetDetailsView())
	{
		DetailsViewInterface->SetGenericLayoutDetailsDelegate(FOnGetDetailCustomizationInstance::CreateSP(this, &SMarkedFrameDetails::MakeDetailsCustomization));
	}

	// Back the details view with an owned copy of the marked frame rather than a raw pointer into the MovieScene's
	// marked frame array, because that array can reallocate or shift when marks are added or removed while this
	// widget is alive. Edits are written back to the MovieScene by index in NotifyPostChange().
	UScriptStruct* const MarkedFrameStruct = FMovieSceneMarkedFrame::StaticStruct();
	StructData = MakeShared<FStructOnScope>(MarkedFrameStruct);
	MarkedFrameStruct->CopyScriptStruct(StructData->GetStructMemory(), &SeedMarkedFrame);
	DetailsView->SetStructureData(StructData);

	ChildSlot
	[
		DetailsView->GetWidget().ToSharedRef()
	];

	// The marks lock only disables the Start Frame and End Frame rows (see AddStartFrameRow and
	// AddEndFrameRow); the rest of the panel stays editable while locked
	SetEnabled(TAttribute<bool>::CreateSP(this, &SMarkedFrameDetails::CanEditMarkedFrameIgnoringLock));

	// Anything can edit or reorder the marked frames while this panel is alive, so follow this panel's
	// mark through external changes (see HandleMovieSceneDataChanged and OnMarkedFrameChanged)
	DataChangedHandle = Sequencer->OnMovieSceneDataChanged().AddSP(this, &SMarkedFrameDetails::HandleMovieSceneDataChanged);
	ActivateSequenceHandle = Sequencer->OnActivateSequence().AddSP(this, &SMarkedFrameDetails::HandleActivateSequence);
	FocusedMovieScene->EventHandlers.Link(MarkedFrameEventHandler, this);

	if (Layout == EMarkedFrameDetailsLayout::Dialog && InArgs._AutoFocusLabel)
	{
		// The Label box is created by the details-view layout, which may build a tick after construction. Wait for it.
		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SMarkedFrameDetails::FocusLabelTextBox));
	}
}

SMarkedFrameDetails::~SMarkedFrameDetails()
{
#if WITH_EDITORONLY_DATA
	// The color picker is non-modal and its callbacks are bound weakly to this widget. If we are
	// destroyed while a picker session is open (e.g. the sidebar rebuilds for a new selection), the
	// close callback can no longer run, so close the picker and balance the session transaction here
	// or the undo buffer is corrupted for the rest of the session.
	if (bColorPickerOpen)
	{
		DestroyColorPicker();
	}

	if (ColorPickerTransactionIndex.IsSet() && GEditor)
	{
		GEditor->EndTransaction();
		ColorPickerTransactionIndex.Reset();
	}
#endif

	// Same protection for a frame-slider drag. The spinbox teardown backstop cannot run this widget's
	// weak-bound callbacks, so balance its transaction here.
	if (bIsInFrameSliderTransaction && GEditor)
	{
		CloseFrameSliderTransaction(TOptional<FFrameNumber>());
	}

	if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
	{
		Sequencer->OnMovieSceneDataChanged().Remove(DataChangedHandle);
		Sequencer->OnActivateSequence().Remove(ActivateSequenceHandle);
	}
}

void SMarkedFrameDetails::Tick(const FGeometry& InGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(InGeometry, InCurrentTime, InDeltaTime);

	// Safety net for a frame-slider drag that lost mouse capture. The SSpinBox that captured the mouse does not
	// route OnMouseCaptureLost here, so OnEndSliderMovement can be skipped, leaving the batched transaction open and
	// suppressing typed edits until the next drag. Once the left button is no longer held, close it out like a
	// normal end-of-drag. During a live drag the button stays down, so this does not fire mid-gesture. Keyboard
	// spins begin with no button down and are exempt.
	const bool bLeftMouseButtonPressed = FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton);

	// Clear a stuck slider-movement flag here too or typed edits keep clamping like slider edits
	// after a capture-lost drag
	if (bIsInFrameSliderMovement && bFrameSliderMovementFromMouseDrag && !bLeftMouseButtonPressed)
	{
		bIsInFrameSliderMovement = false;
	}

	if (bIsInFrameSliderTransaction
		&& bFrameSliderMovementFromMouseDrag
		&& !bLeftMouseButtonPressed
		&& GEditor)
	{
		TOptional<FFrameNumber> AppliedFrame;
		if (ActiveFrameSliderGetValue)
		{
			AppliedFrame = Private::RoundToFrame(ActiveFrameSliderGetValue());
		}
		CloseFrameSliderTransaction(AppliedFrame);

		// This close is a drag end too, so the drag's queued spin commit can still deliver on the
		// spinbox's next tick. The raw spinbox value is unreadable from here, so arm the value-blind filter.
		bTrailingDragFilterDropsAnyValue = true;
		TrailingDragFilterArmedFrame = GFrameCounter;

		SyncSelectionToMarkedFrameIndex();
	}
}

void SMarkedFrameDetails::CloseFrameSliderTransaction(const TOptional<FFrameNumber>& InAppliedFrame)
{
	// A drag that changed nothing net (Escape-cancelled or released at its start value) is cancelled
	// instead of depositing a no-op transaction. Compare the mark's applied value, not the spinbox's,
	// because the drag clamp can move the mark even when the spinbox round-trips.
	if (InAppliedFrame.IsSet() && FrameSliderDragState.IsUnchanged(InAppliedFrame.GetValue(), MarkedFrameIndex))
	{
		GEditor->CancelTransaction(FrameSliderTransactionIndex);
	}
	else
	{
		GEditor->EndTransaction();
	}

	bIsInFrameSliderTransaction = false;
	ActiveFrameSliderGetValue = nullptr;
}

void SMarkedFrameDetails::NotifyPreChange(FProperty* const InProperty)
{
	if (UMovieScene* const MovieScene = WeakMovieSceneToModify.Get())
	{
		MovieScene->Modify();
	}

	// The property system writes the edited value into StructData after this call. Refresh the copy
	// from the live mark first so the full-struct write-back in NotifyPostChange can't revert
	// changes made outside this panel (e.g. timeline mark drags) with a stale snapshot.
	SyncStructDataFromMovieScene();
}

void SMarkedFrameDetails::NotifyPreChange(FEditPropertyChain* const InProperty)
{
	if (UMovieScene* const MovieScene = WeakMovieSceneToModify.Get())
	{
		MovieScene->Modify();
	}

	// See the FProperty overload above
	SyncStructDataFromMovieScene();
}

void SMarkedFrameDetails::NotifyPostChange(const FPropertyChangedEvent& InPropertyChangedEvent, FProperty* const InProperty)
{
#if WITH_EDITORONLY_DATA
	// Newly enabling "Use Custom Color" defaults the color to an unused preset before the
	// write-back commits it, inside this edit's transaction
	ApplyDefaultCustomColorOnEnable(InPropertyChangedEvent.GetPropertyName());
#endif
	WriteStructDataToMovieScene();
}

void SMarkedFrameDetails::NotifyPostChange(const FPropertyChangedEvent& InPropertyChangedEvent, FEditPropertyChain* const InProperty)
{
#if WITH_EDITORONLY_DATA
	ApplyDefaultCustomColorOnEnable(InPropertyChangedEvent.GetPropertyName());
#endif
	WriteStructDataToMovieScene();
}

bool SMarkedFrameDetails::CanEditMarkedFrame() const
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	return Sequencer.IsValid() && FSequencerMarkedFrameHelper::CanEditMarkedFrames(*Sequencer, /*bInShowError=*/false);
}

bool SMarkedFrameDetails::CanEditMarkedFrameIgnoringLock() const
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	return Sequencer.IsValid() && FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(*Sequencer, /*bInShowError=*/false);
}

bool SMarkedFrameDetails::IsRange() const
{
	return bIsRange;
}

int32 SMarkedFrameDetails::GetMarkedFrameIndex() const
{
	return MarkedFrameIndex;
}

void SMarkedFrameDetails::OnMarkedFrameAdded(const FMovieSceneMarkedFrame& InAddedMarkedFrame, const int32 InMarkIndex)
{
	// Scripting adds and deletes fire no sequencer data-changed notify, so re-resolve the followed mark now
	HandleMovieSceneDataChanged(EMovieSceneDataChangeType::Unknown);
}

void SMarkedFrameDetails::OnMarkedFrameRemoved(const FMovieSceneMarkedFrame& InRemovedMarkedFrame, const int32 InMarkIndex)
{
	HandleMovieSceneDataChanged(EMovieSceneDataChangeType::Unknown);
}

void SMarkedFrameDetails::OnMarkedFrameChanged(const FMovieSceneMarkedFrame& InPreEditMarkedFrame, const FMovieSceneMarkedFrame& InPostEditMarkedFrame, const int32 InMarkIndex)
{
	// Any writer can edit this panel's mark by index (e.g. a timeline drag while the edit dialog is open).
	// Follow the edit in the backing copy so HandleMovieSceneDataChanged can still find the mark by content
	// once the writer's data-changed notify lands. Match by index, not content, so a second panel showing
	// a duplicate-content mark does not adopt this edit as its own.
	FMovieSceneMarkedFrame* const EditedMarkedFrame = GetEditedMarkedFramePtr();
	if (EditedMarkedFrame && InMarkIndex == MarkedFrameIndex)
	{
		FMovieSceneMarkedFrame::StaticStruct()->CopyScriptStruct(EditedMarkedFrame, &InPostEditMarkedFrame);
		SetIsRange(InPostEditMarkedFrame.IsRange());
	}
}

void SMarkedFrameDetails::OnMarkedFramesSorted()
{
	// A sort fires no data-changed notify, so re-resolve the followed mark's index now
	HandleMovieSceneDataChanged(EMovieSceneDataChangeType::Unknown);
}

void SMarkedFrameDetails::HandleMovieSceneDataChanged(const EMovieSceneDataChangeType InDataChangeType)
{
	const UMovieScene* const MovieScene = WeakMovieSceneToModify.Get();
	const FMovieSceneMarkedFrame* const EditedMarkedFrame = GetEditedMarkedFramePtr();
	if (!MovieScene || !EditedMarkedFrame)
	{
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	const int32 PreviousMarkedFrameCount = LastMarkedFrameCount;
	LastMarkedFrameCount = MarkedFrames.Num();

	// Still at the same index with identical content. This is the common case, including this panel's own edits.
	if (MarkedFrames.IsValidIndex(MarkedFrameIndex)
		&& MarkedFrames[MarkedFrameIndex].IsIdenticalTo(*EditedMarkedFrame))
	{
		bMarkRemovalReported = false;
		return;
	}

	// The array was reordered around this panel's mark (another mark was added, deleted, or dragged past it)
	for (int32 Index = 0; Index < MarkedFrames.Num(); ++Index)
	{
		if (MarkedFrames[Index].IsIdenticalTo(*EditedMarkedFrame))
		{
			MarkedFrameIndex = Index;
			bMarkRemovalReported = false;
			return;
		}
	}

	// The content is nowhere in the array and the array shrank, so the mark was deleted or its add undone.
	// A single delete can raise more than one event (a sort before the removal when the drag left the array
	// unsorted), so latch the report rather than re-testing an already-updated count on the later event.
	if (MarkedFrames.Num() < PreviousMarkedFrameCount || bMarkRemovalReported || !MarkedFrames.IsValidIndex(MarkedFrameIndex))
	{
		bMarkRemovalReported = true;
		OnMarkedFrameRemovedDelegate.ExecuteIfBound();
		return;
	}

	// The array was rewritten wholesale at the same or larger size (undo/redo). Adopt the mark now at
	// this index, matching how the sidebar resolves after undo.
	SyncStructDataFromMovieScene();
	SetIsRange(MarkedFrames[MarkedFrameIndex].IsRange());
}

void SMarkedFrameDetails::HandleActivateSequence(FMovieSceneSequenceIDRef InSequenceID)
{
	// FSequencer::PostUndo re-sorts the marked frames and then broadcasts this event with no
	// data-changed notify, so this is the panel's only signal to re-resolve after undo/redo
	HandleMovieSceneDataChanged(EMovieSceneDataChangeType::Unknown);
}

TSharedRef<IDetailCustomization> SMarkedFrameDetails::MakeDetailsCustomization()
{
	return MakeShared<FMarkedFrameRootDetailsCustomization>(SharedThis(this));
}

void SMarkedFrameDetails::CustomizeMarkedFrameDetails(IDetailLayoutBuilder& InDetailBuilder)
{
	TArray<TSharedPtr<FStructOnScope>> Structs;
	InDetailBuilder.GetStructsBeingCustomized(Structs);
	if (Structs.IsEmpty() || Structs[0]->GetStruct() != FMovieSceneMarkedFrame::StaticStruct())
	{
		return;
	}

	const bool bIsDialogLayout = (Layout == EMarkedFrameDetailsLayout::Dialog);
	const UStruct* const MarkedFrameStruct = FMovieSceneMarkedFrame::StaticStruct();

	const FName LabelProperty            = GET_MEMBER_NAME_CHECKED(FMovieSceneMarkedFrame, Label);
	const FName DeterminismFenceProperty = GET_MEMBER_NAME_CHECKED(FMovieSceneMarkedFrame, bIsDeterminismFence);
	const FName InclusiveTimeProperty    = GET_MEMBER_NAME_CHECKED(FMovieSceneMarkedFrame, bIsInclusiveTime);
#if WITH_EDITORONLY_DATA
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	const FName FrameNumberProperty      = GET_MEMBER_NAME_CHECKED(FMovieSceneMarkedFrame, FrameNumber);
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	const FName DeprecatedColorProperty  = GET_MEMBER_NAME_CHECKED(FMovieSceneMarkedFrame, Color_DEPRECATED);
	const FName CommentProperty          = GET_MEMBER_NAME_CHECKED(FMovieSceneMarkedFrame, Comment);
	const FName UseCustomColorProperty   = GET_MEMBER_NAME_CHECKED(FMovieSceneMarkedFrame, bUseCustomColor);
	const FName CustomColorProperty      = GET_MEMBER_NAME_CHECKED(FMovieSceneMarkedFrame, CustomColor);
#endif

	// The header names the mark kind. SetIsRange re-runs this customization when the kind flips.
	IDetailCategoryBuilder& Category = InDetailBuilder.EditCategory(TEXT("Marked Frame")
		, bIsRange ? LOCTEXT("MarkRangeHeader", "Mark Range") : LOCTEXT("MarkHeader", "Mark"));

	auto AddProperty = [&InDetailBuilder, &Category, MarkedFrameStruct](const FName InPropertyName) -> IDetailPropertyRow&
	{
		return Category.AddProperty(InDetailBuilder.GetProperty(InPropertyName, MarkedFrameStruct));
	};

	// The frame range is shown as custom Start/End rows, so hide the raw range/frame storage
	InDetailBuilder.HideProperty(TEXT("Range"), MarkedFrameStruct);
#if WITH_EDITORONLY_DATA
	InDetailBuilder.HideProperty(FrameNumberProperty, MarkedFrameStruct);
	InDetailBuilder.HideProperty(DeprecatedColorProperty, MarkedFrameStruct);
#endif

	// Every visible row is claimed explicitly because a customization adds its rows before the default-generated ones,
	// so the order has to be fully specified. The dialog leads with Label/Comment. The sidebar leads with
	// the frame range. Both then share the color and determinism-fence rows below.
	if (bIsDialogLayout)
	{
		// The label and comment are edited via custom focusable text boxes rather than the default property
		// rows, so committing them with Enter can join the dialog's Enter-to-close flow
		InDetailBuilder.HideProperty(LabelProperty, MarkedFrameStruct);
		LabelTextBox = MakeTextInput(&FMovieSceneMarkedFrame::Label);
		AddWidgetRow(Category, MakeRowLabel(LOCTEXT("LabelLabel", "Label")), LabelTextBox.ToSharedRef());

#if WITH_EDITORONLY_DATA
		InDetailBuilder.HideProperty(CommentProperty, MarkedFrameStruct);
		AddWidgetRow(Category, MakeRowLabel(LOCTEXT("CommentLabel", "Comment")), MakeTextInput(&FMovieSceneMarkedFrame::Comment));
#endif

		AddStartFrameRow(Category);
		AddEndFrameRow(Category);
	}
	else
	{
		AddStartFrameRow(Category);
		AddEndFrameRow(Category);

		IDetailPropertyRow& LabelRow = AddProperty(LabelProperty);
		// The label has no meaningful default to reset to
		LabelRow.OverrideResetToDefault(FResetToDefaultOverride::Hide());
		AddFillWidthProperty(LabelRow);
#if WITH_EDITORONLY_DATA
		AddFillWidthProperty(AddProperty(CommentProperty));
#endif
	}

#if WITH_EDITORONLY_DATA
	AddProperty(UseCustomColorProperty);

	// See AddCustomColorRow. The default row would not update while dragging in the color picker.
	CustomColorPropertyHandle = InDetailBuilder.GetProperty(CustomColorProperty, MarkedFrameStruct);
	InDetailBuilder.HideProperty(CustomColorPropertyHandle);
	AddCustomColorRow(Category);
#endif

	// The determinism-fence properties act on a single frame (the marked frame's start), so they don't apply to a
	// mark range. Keep them last, visible, but disabled while this is a mark range.
	const TAttribute<bool> bEnabledForMarkOnly = TAttribute<bool>::CreateLambda([this]
		{
			return !bIsRange;
		});

	AddProperty(DeterminismFenceProperty).IsEnabled(bEnabledForMarkOnly);
	AddProperty(InclusiveTimeProperty).IsEnabled(bEnabledForMarkOnly);
}

FDetailWidgetRow& SMarkedFrameDetails::AddWidgetRow(IDetailCategoryBuilder& InCategoryBuilder, const TSharedRef<SWidget>& InNameWidget, const TSharedRef<SWidget>& InValueWidget, const TSharedPtr<SWidget>& InExtensionWidget)
{
	FDetailWidgetRow& Row = InCategoryBuilder.AddCustomRow(FText::GetEmpty());

	Row.NameContent()
	.HAlign(HAlign_Fill)
	[
		InNameWidget
	];

	// Fill so the value widget stretches to the row's extension slot instead of stopping at its desired width
	Row.ValueContent()
	.HAlign(HAlign_Fill)
	.MinDesiredWidth(125.f)
	[
		InValueWidget
	];

	if (InExtensionWidget.IsValid())
	{
		Row.ExtensionContent()
		[
			InExtensionWidget.ToSharedRef()
		];
	}

	return Row;
}

void SMarkedFrameDetails::AddFillWidthProperty(IDetailPropertyRow& InPropertyRow)
{
	TSharedPtr<SWidget> NameWidget;
	TSharedPtr<SWidget> ValueWidget;
	InPropertyRow.GetDefaultWidgets(NameWidget, ValueWidget, /*bAddWidgetDecoration=*/true);

	InPropertyRow.CustomWidget()
		.NameContent()
		[
			NameWidget.ToSharedRef()
		]
		.ValueContent()
		.HAlign(HAlign_Fill)
		.MinDesiredWidth(125.f)
		[
			ValueWidget.ToSharedRef()
		];
}

void SMarkedFrameDetails::AddStartFrameRow(IDetailCategoryBuilder& InCategoryBuilder)
{
	AddWidgetRow(InCategoryBuilder
		, MakeRowLabel(LOCTEXT("StartFrameLabel", "Start Frame"), TAttribute<FText>::CreateSP(this, &SMarkedFrameDetails::GetFrameRowToolTipText))
		, MakeStartFrameInput()
		, MakeSetToPlayheadButton(/*InIsEnabled=*/true
			, LOCTEXT("SetStartFrameToPlayheadToolTip", "Set the start frame to the playhead's current frame")
			, [this](const FFrameNumber InFrame)
				{
					// Same behavior as typing the playhead's frame into the spinbox
					if (InFrame != Private::RoundToFrame(GetStartFrameValue()))
					{
						ApplyStartFrame(InFrame, /*bInKeepSingleFrameMark=*/!bIsRange, /*bInCreateTransaction=*/true, /*bInAllowStructureRefresh=*/true);
					}
				}))
		// The marks lock disables only the frame rows; the rest of the panel stays editable
		.IsEnabled(TAttribute<bool>::CreateSP(this, &SMarkedFrameDetails::CanEditMarkedFrame));
}

void SMarkedFrameDetails::AddEndFrameRow(IDetailCategoryBuilder& InCategoryBuilder)
{
	AddWidgetRow(InCategoryBuilder, MakeEndFrameLabel(), MakeEndFrameInput()
		, MakeSetToPlayheadButton(
			TAttribute<bool>::CreateLambda([this]
				{
					return bIsRange;
				})
			, LOCTEXT("SetEndFrameToPlayheadToolTip", "Set the end frame to the playhead's current frame")
			, [this](const FFrameNumber InFrame)
				{
					if (InFrame != Private::RoundToFrame(GetEndFrameValue()))
					{
						ApplyEndFrame(InFrame, /*bInCreateTransaction=*/true, /*bInAllowStructureRefresh=*/true);
					}
				}))
		// See AddStartFrameRow. Also disables the End Frame checkbox, so the lock blocks mark/range conversion
		.IsEnabled(TAttribute<bool>::CreateSP(this, &SMarkedFrameDetails::CanEditMarkedFrame));
}

TSharedRef<SWidget> SMarkedFrameDetails::MakeRowLabel(const FText& InText, const TAttribute<FText>& InToolTipText)
{
	return SNew(STextBlock)
		.Text(InText)
		.ToolTipText(InToolTipText)
		.Font(IDetailLayoutBuilder::GetDetailFont());
}

FText SMarkedFrameDetails::GetFrameRowToolTipText() const
{
	// Only explain the lock. Read-only disables the whole panel, so no row-specific explanation applies.
	if (CanEditMarkedFrameIgnoringLock() && !CanEditMarkedFrame())
	{
		return LOCTEXT("FrameRowLockedToolTip", "Locked marks and mark ranges cannot be moved. Unlock them with Lock All Marks and Mark Ranges.");
	}

	return FText::GetEmpty();
}

TSharedRef<SEditableTextBox> SMarkedFrameDetails::MakeTextInput(FString FMovieSceneMarkedFrame::* const InTextProperty)
{
	return SNew(SEditableTextBox)
		.Font(IDetailLayoutBuilder::GetDetailFont())
		.SelectAllTextWhenFocused(true)
		.RevertTextOnEscape(true)
		.ClearKeyboardFocusOnCommit(true)
		.Text_Lambda([this, InTextProperty]
			{
				const FMovieSceneMarkedFrame* const MarkedFrame = GetEditedMarkedFramePtr();
				return MarkedFrame ? FText::FromString(MarkedFrame->*InTextProperty) : FText::GetEmpty();
			})
		.OnTextCommitted_Lambda([this, InTextProperty](const FText& InText, const ETextCommit::Type InCommitType)
			{
				OnTextPropertyCommitted(InTextProperty, InText, InCommitType);
			});
}

TSharedRef<SWidget> SMarkedFrameDetails::MakeFrameInput(const TAttribute<bool>& InIsEnabled
	, TFunction<double()> InGetValue
	, TFunction<void(const FFrameNumber, const bool, const bool)> InApplyFrame)
{
	return SNew(SSpinBox<double>)
		.IsEnabled(InIsEnabled)
		.ToolTipText(this, &SMarkedFrameDetails::GetFrameRowToolTipText)
		.Style(&FAppStyle::Get().GetWidgetStyle<FSpinBoxStyle>(TEXT("SpinBox")))
		.TypeInterface(NumericTypeInterface)
		.MinValue(TOptional<double>())
		.MaxValue(TOptional<double>())
		.ClearKeyboardFocusOnCommit(true)
		.Delta(this, &SMarkedFrameDetails::GetFrameInputDelta)
		.LinearDeltaSensitivity(25)
		.Value_Lambda([InGetValue]
			{
				return InGetValue();
			})
		.OnBeginSliderMovement_Lambda([this, InGetValue]
			{
				TrailingDragFrameToIgnore.Reset();
				bTrailingDragFilterDropsAnyValue = false;
				FrameSliderDragState.Capture(Private::RoundToFrame(InGetValue()), MarkedFrameIndex);
				ActiveFrameSliderGetValue = InGetValue;
				OnBeginFrameSliderMovement();
			})
		.OnEndSliderMovement(SSpinBox<double>::FOnValueChanged::CreateSPLambda(this, [this, InGetValue, InApplyFrame](const double InValue)
			{
				// An aborted press (Escape before the drag threshold) commits with no OnValueChanged
				// echo, leaving the latch set. Clear it or it eats the next genuine change.
				bIgnoreNextFrameValueChanged = false;

				// An aborted press (Escape before the drag threshold) reaches here without a drag ever
				// beginning. Remember whether one did so the apply and selection catch-up below can be skipped.
				const bool bWasInFrameSliderMovement = bIsInFrameSliderMovement;

				// Without a drag the value is unchanged and the apply would only dirty the asset with no undo entry
				if (bWasInFrameSliderMovement)
				{
					InApplyFrame(Private::RoundToFrame(InValue), /*bInCreateTransaction=*/false, /*bInAllowStructureRefresh=*/true);
				}

				// Cleared only after the apply above so the drag's final value still clamps at the opposite bound
				bIsInFrameSliderMovement = false;

				const FFrameNumber AppliedFrame = Private::RoundToFrame(InGetValue());

				if (GEditor && bIsInFrameSliderTransaction)
				{
					CloseFrameSliderTransaction(AppliedFrame);
				}

				ArmTrailingDragCommitFilter(InValue);

				// Without a drag there is no deferred selection to catch up, and running the sync anyway
				// would collapse a multi-mark selection to this panel's mark
				if (bWasInFrameSliderMovement)
				{
					// Catch up the selection move deferred during the drag (see ApplyFrameEditLive)
					SyncSelectionToMarkedFrameIndex();
				}
			}))
		.OnValueChanged_Lambda([this, InGetValue, InApplyFrame](const double InValue)
			{
				// Typed/arrow-key commits fire OnValueCommitted then OnValueChanged with the same value.
				// The commit was already handled there, so skip the echo or it applies twice.
				if (bIgnoreNextFrameValueChanged)
				{
					bIgnoreNextFrameValueChanged = false;
					return;
				}

				const FFrameNumber NewFrame = Private::RoundToFrame(InValue);

				// A capture-lost close arms this without a value to compare, so drop the queued spin
				// commit purely by its timing. The same one-frame window as the value filter applies.
				if (bTrailingDragFilterDropsAnyValue)
				{
					bTrailingDragFilterDropsAnyValue = false;
					if (GFrameCounter <= TrailingDragFilterArmedFrame + 1)
					{
						return;
					}
				}

				// A drag that ended pinned at the clamp leaves one queued spin commit carrying the raw
				// value, delivered on the next tick. Drop it when it arrives. A mismatch within the window
				// applies normally with the filter kept armed. The queued commit cannot arrive later than
				// the next frame, so an older filter is stale and must not eat a genuine change.
				// Ctrl/Shift drags deliver the queued value unsnapped, so snap before comparing. Plain
				// deliveries arrive snapped, making the snap a no-op for them.
				if (TrailingDragFrameToIgnore.IsSet())
				{
					if (GFrameCounter > TrailingDragFilterArmedFrame + 1)
					{
						TrailingDragFrameToIgnore.Reset();
					}
					else if (Private::RoundToFrame(FMath::GridSnap(InValue, GetFrameInputDelta())) == TrailingDragFrameToIgnore.GetValue())
					{
						TrailingDragFrameToIgnore.Reset();
						return;
					}
				}

				// Apply continuously mid-drag within the slider transaction
				if (bIsInFrameSliderTransaction)
				{
					InApplyFrame(NewFrame, /*bInCreateTransaction=*/false, /*bInAllowStructureRefresh=*/false);
				}
				// A mouse-wheel spin commits only through here (CommittedViaSpin never fires OnValueCommitted),
				// so apply it transactionally or the wheel edit is silently dropped. Skip no-op values, because a
				// drag release can leave one queued spin commit that fires after the drag transaction closed.
				else if (NewFrame != Private::RoundToFrame(InGetValue()))
				{
					InApplyFrame(NewFrame, /*bInCreateTransaction=*/true, /*bInAllowStructureRefresh=*/true);
				}
			})
		.OnValueCommitted(SSpinBox<double>::FOnValueCommitted::CreateSPLambda(this, [this, InGetValue, InApplyFrame](const double InValue, const ETextCommit::Type InCommitType)
			{
				// The dialog binds this to recover focus after a typed Enter clears it, so a second Enter closes it
				if (InCommitType == ETextCommit::OnEnter)
				{
					OnFrameCommittedViaEnter.ExecuteIfBound();
				}

				// Any commit means the drag's queued spin commit either already fired or never existed
				TrailingDragFrameToIgnore.Reset();
				bTrailingDragFilterDropsAnyValue = false;

				// Slider drags apply in OnEndSliderMovement. Typed and arrow-key commits are handled here.
				if (bIsInFrameSliderTransaction)
				{
					return;
				}

				// Set even when nothing changed so the echo can't open a junk transaction
				bIgnoreNextFrameValueChanged = true;

				const FFrameNumber NewFrame = Private::RoundToFrame(InValue);
				if (NewFrame != Private::RoundToFrame(InGetValue()))
				{
					InApplyFrame(NewFrame, /*bInCreateTransaction=*/true, /*bInAllowStructureRefresh=*/true);
				}
			}));
}

TSharedRef<SWidget> SMarkedFrameDetails::MakeStartFrameInput()
{
	return MakeFrameInput(/*InIsEnabled=*/true
		, [this]
			{
				return GetStartFrameValue();
			}
		, [this](const FFrameNumber InNewStart, const bool bInCreateTransaction, const bool bInAllowStructureRefresh)
			{
				// For a mark (not a mark range), keep the end synced to the start so editing the start moves the mark
				// rather than accidentally turning it into a mark range
				ApplyStartFrame(InNewStart, /*bInKeepSingleFrameMark=*/!bIsRange, bInCreateTransaction, bInAllowStructureRefresh);
			});
}

TSharedRef<SWidget> SMarkedFrameDetails::MakeEndFrameInput()
{
	return MakeFrameInput(
		TAttribute<bool>::CreateLambda([this]
			{
				return bIsRange;
			})
		, [this]
			{
				return GetEndFrameValue();
			}
		, [this](const FFrameNumber InNewEnd, const bool bInCreateTransaction, const bool bInAllowStructureRefresh)
			{
				ApplyEndFrame(InNewEnd, bInCreateTransaction, bInAllowStructureRefresh);
			});
}

TSharedRef<SWidget> SMarkedFrameDetails::MakeSetToPlayheadButton(const TAttribute<bool>& InIsEnabled
	, const FText& InToolTipText
	, TFunction<void(const FFrameNumber)> InApplyFrame)
{
	// The negative left margin cancels the padding the details row hard-codes between the value and
	// extension slots (see SDetailSingleItemRow), so the button sits flush against the frame spinbox
	return SNew(SBox)
		.Padding(FMargin(-6.f, 0.f, 6.f, 0.f))
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
			.ContentPadding(2.f)
			.IsEnabled(InIsEnabled)
			.ToolTipText(InToolTipText)
			.OnClicked_Lambda([this, InApplyFrame = MoveTemp(InApplyFrame)]
				{
					if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
					{
						// Same playhead frame convention as adding a mark at the play position
						InApplyFrame(Sequencer->GetLocalTime().Time.FloorToFrame());
					}
					return FReply::Handled();
				})
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush(TEXT("Icons.Use")))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]
		];
}

TSharedRef<SWidget> SMarkedFrameDetails::MakeEndFrameLabel()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("EndFrameLabel", "End Frame"))
			.ToolTipText(this, &SMarkedFrameDetails::GetFrameRowToolTipText)
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		.Padding(6.f, 0.f, 6.f, 0.f)
		[
			SNew(SCheckBox)
			.IsChecked_Lambda([this]
				{
					return bIsRange ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
			.OnCheckStateChanged(this, &SMarkedFrameDetails::OnEndFrameEnabledChanged)
			.ToolTipText_Lambda([this]
				{
					const FText LockedToolTip = GetFrameRowToolTipText();
					return LockedToolTip.IsEmpty()
						? LOCTEXT("EndFrameCheckboxTooltip", "Enable the end frame to make this a mark range. Disable to collapse it back to a single-frame mark.")
						: LockedToolTip;
				})
		];
}

FMovieSceneMarkedFrame* SMarkedFrameDetails::GetEditedMarkedFramePtr() const
{
	return StructData.IsValid() ? reinterpret_cast<FMovieSceneMarkedFrame*>(StructData->GetStructMemory()) : nullptr;
}

double SMarkedFrameDetails::GetFrameValue(const bool bInEndFrame) const
{
	const FMovieSceneMarkedFrame* MarkedFrame = nullptr;

	if (const UMovieScene* const MovieScene = WeakMovieSceneToModify.Get())
	{
		const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
		if (MarkedFrames.IsValidIndex(MarkedFrameIndex))
		{
			MarkedFrame = &MarkedFrames[MarkedFrameIndex];
		}
	}

	if (!MarkedFrame)
	{
		return 0.0;
	}

	const FFrameNumber FrameNumber = bInEndFrame ? MarkedFrame->GetEndFrame() : MarkedFrame->GetStartFrame();
	return FrameNumber.Value;
}

double SMarkedFrameDetails::GetStartFrameValue() const
{
	return GetFrameValue(/*bInEndFrame=*/false);
}

double SMarkedFrameDetails::GetEndFrameValue() const
{
	return GetFrameValue(/*bInEndFrame=*/true);
}

FText SMarkedFrameDetails::GetEditTransactionText(const bool bInRange)
{
	return bInRange
		? LOCTEXT("EditMarkRangeTransaction", "Edit Mark Range")
		: LOCTEXT("EditMarkTransaction", "Edit Mark");
}

void SMarkedFrameDetails::ApplyFrameEditLive(TFunctionRef<void(FMovieSceneMarkedFrame&)> InMutateMarkedFrame, const bool bInCreateTransaction, const bool bInAllowStructureRefresh)
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	// Not the lock-aware check: the marks lock only disables the frame rows, and label, comment, and
	// color edits arriving here must still commit while locked
	UMovieScene* const MovieScene = WeakMovieSceneToModify.Get();
	if (!FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(MovieScene, /*bInShowError=*/false))
	{
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	if (!MarkedFrames.IsValidIndex(MarkedFrameIndex))
	{
		return;
	}

	const bool bWasRange = MarkedFrames[MarkedFrameIndex].IsRange();

	const FText TransactionText = GetEditTransactionText(bWasRange);
	const FScopedTransaction ScopedTransaction(TransactionText, bInCreateTransaction);

	MovieScene->Modify();

	FMovieSceneMarkedFrame EditedMarkedFrame = MarkedFrames[MarkedFrameIndex];
	InMutateMarkedFrame(EditedMarkedFrame);
	MovieScene->SetMarkedFrame(MarkedFrameIndex, EditedMarkedFrame);

	// The frame mutators write by index without maintaining sort. Restore it, remapping every selected
	// index (plus our own) through the sort so a multi-selection survives the edit. While a slider drag
	// is in flight the live selection is stale (its update is deferred), so remap the carried drag list.
	FSequencerSelection& SequencerSelection = Sequencer->GetSelection();
	FMarkedFrameSelection& MarkedFrameSelection = SequencerSelection.MarkedFrames;

	TArray<int32> RemappedIndices = bIsInFrameSliderTransaction
		? DeferredDragSelection
		: MarkedFrameSelection.GetSelected().Array();
	const int32 EditedIndexSlot = RemappedIndices.Add(MarkedFrameIndex);

	// The sort event synchronously re-resolves MarkedFrameIndex, so compare against the pre-sort index
	const int32 PreSortMarkedFrameIndex = MarkedFrameIndex;
	MovieScene->SortMarkedFramesAndRemapIndices(RemappedIndices);

	const int32 NewMarkedFrameIndex = RemappedIndices[EditedIndexSlot];
	RemappedIndices.RemoveAt(EditedIndexSlot);

	if (bIsInFrameSliderTransaction)
	{
		// Defer the selection move while a slider drag is in flight. Changing the selection rebuilds the sidebar,
		// destroying this widget mid-drag with its transaction open. OnEndSliderMovement applies the carried list
		// once the drag finishes (see SyncSelectionToMarkedFrameIndex).
		DeferredDragSelection = RemappedIndices;
	}

	if (NewMarkedFrameIndex != INDEX_NONE && NewMarkedFrameIndex != PreSortMarkedFrameIndex)
	{
		MarkedFrameIndex = NewMarkedFrameIndex;

		if (!bIsInFrameSliderTransaction)
		{
			// Undoing this edit also restores which marks were selected
			SequencerSelection.TransactMarkSelection(*Sequencer, *MovieScene);

			MarkedFrameSelection.Empty();
			for (const int32 RemappedIndex : RemappedIndices)
			{
				if (RemappedIndex != INDEX_NONE)
				{
					MarkedFrameSelection.Select(RemappedIndex);
				}
			}
			MarkedFrameSelection.Select(MarkedFrameIndex);
		}
	}

	SetIsRange(MarkedFrames[MarkedFrameIndex].IsRange());

	const EMovieSceneDataChangeType DataChangeType = bInAllowStructureRefresh && bWasRange != bIsRange
		? EMovieSceneDataChangeType::MovieSceneStructureItemsChanged
		: EMovieSceneDataChangeType::TrackValueChanged;
	// Sync the grid-backing copy before notifying, so HandleMovieSceneDataChanged (and a subsequent
	// property-grid edit) never sees a stale frame range
	SyncStructDataFromMovieScene();

	Sequencer->NotifyMovieSceneDataChanged(DataChangeType);
}

void SMarkedFrameDetails::SetIsRange(const bool bInIsRange)
{
	if (bIsRange == bInIsRange)
	{
		return;
	}

	bIsRange = bInIsRange;

	// Only the sidebar shows the category header that names the mark kind. The refresh rebuilds this
	// panel's rows, so it must not run inside the widget callback the flip originated from.
	if (Layout == EMarkedFrameDetailsLayout::Sidebar && !bPendingDetailsViewRefresh)
	{
		bPendingDetailsViewRefresh = true;
		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SMarkedFrameDetails::HandleDeferredDetailsViewRefresh));
	}
}

EActiveTimerReturnType SMarkedFrameDetails::HandleDeferredDetailsViewRefresh(const double InCurrentTime, const float InDeltaTime)
{
	bPendingDetailsViewRefresh = false;

	if (DetailsView.IsValid())
	{
		if (IDetailsView* const DetailsViewInterface = DetailsView->GetDetailsView())
		{
			DetailsViewInterface->ForceRefresh();
		}
	}

	return EActiveTimerReturnType::Stop;
}

void SMarkedFrameDetails::SyncSelectionToMarkedFrameIndex()
{
	// The marked frame array can change out from under a deferred selection catch-up (e.g. the mark was deleted
	// between the drag start and this call), so don't select a stale index
	const UMovieScene* const MovieScene = WeakMovieSceneToModify.Get();
	if (!MovieScene)
	{
		DeferredDragSelection.Empty();
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	if (!MarkedFrames.IsValidIndex(MarkedFrameIndex))
	{
		DeferredDragSelection.Empty();
		return;
	}

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		DeferredDragSelection.Empty();
		return;
	}

	const int32 NumMarkedFrames = MarkedFrames.Num();

	TSet<int32> TargetSelection;
	for (const int32 CarriedIndex : DeferredDragSelection)
	{
		if (CarriedIndex != INDEX_NONE && CarriedIndex < NumMarkedFrames)
		{
			TargetSelection.Add(CarriedIndex);
		}
	}
	TargetSelection.Add(MarkedFrameIndex);
	DeferredDragSelection.Empty();

	// Always re-select, even when the selected set is unchanged, because the drag can have swapped mark indices
	// within the selection, and the selection change is what rebuilds the sidebar so every per-mark
	// panel picks up its mark's new index. Skipping it leaves sibling panels editing the wrong mark.
	FMarkedFrameSelection& MarkedFrameSelection = Sequencer->GetSelection().MarkedFrames;
	MarkedFrameSelection.Empty();
	for (const int32 TargetIndex : TargetSelection)
	{
		MarkedFrameSelection.Select(TargetIndex);
	}
}

void SMarkedFrameDetails::ApplyStartFrame(const FFrameNumber InNewStart, const bool bInKeepSingleFrameMark, const bool bInCreateTransaction, const bool bInAllowStructureRefresh)
{
	// A slider drag applies every tick and re-reads the end frame from the previous tick's result, so
	// letting SetRange swap on a crossing compounds each tick and destroys the range. Clamp below the
	// end frame at the timeline edge drag's minimum width instead. Typed commits keep the one-shot swap.
	FFrameNumber NewStart = InNewStart;
	if (bIsInFrameSliderMovement && !bInKeepSingleFrameMark)
	{
		const FFrameNumber EndFrame = Private::RoundToFrame(GetEndFrameValue());
		NewStart = FMath::Min(NewStart, EndFrame - GetMinMarkRangeLength());
	}

	ApplyFrameEditLive([NewStart, bInKeepSingleFrameMark](FMovieSceneMarkedFrame& InMarkedFrame)
		{
			if (bInKeepSingleFrameMark)
			{
				InMarkedFrame.SetRangeStartAndEnd(NewStart);
			}
			else
			{
				InMarkedFrame.SetRange(NewStart, InMarkedFrame.GetEndFrame());
			}
		}
		, bInCreateTransaction
		, bInAllowStructureRefresh);
}

void SMarkedFrameDetails::ApplyEndFrame(const FFrameNumber InNewEnd, const bool bInCreateTransaction, const bool bInAllowStructureRefresh)
{
	// See ApplyStartFrame. Slider drags clamp above the start frame instead of letting SetRange's swap
	// compound across ticks. Typed commits keep the one-shot swap.
	FFrameNumber NewEnd = InNewEnd;
	if (bIsInFrameSliderMovement && bIsRange)
	{
		const FFrameNumber StartFrame = Private::RoundToFrame(GetStartFrameValue());
		NewEnd = FMath::Max(NewEnd, StartFrame + GetMinMarkRangeLength());
	}

	ApplyFrameEditLive([NewEnd](FMovieSceneMarkedFrame& InMarkedFrame)
		{
			InMarkedFrame.SetRange(InMarkedFrame.GetStartFrame(), NewEnd);
		}
		, bInCreateTransaction
		, bInAllowStructureRefresh);
}

double SMarkedFrameDetails::GetFrameInputDelta() const
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	return Sequencer.IsValid() ? FSequencerMarkedFrameHelper::GetDisplayRateDeltaFrameCount(*Sequencer) : 1.0;
}

void SMarkedFrameDetails::ArmTrailingDragCommitFilter(const double InRawSpinBoxValue)
{
	// A drag's last move leaves one queued spin commit that delivers on the next tick and is never
	// cleared on release. The queued value always snaps to the same frame as the release value, so
	// arming with that frame catches the delivery no matter which modifier keys were held. Arming
	// only on a value mismatch missed drags whose modifier was released together with the mouse button.
	TrailingDragFrameToIgnore = Private::RoundToFrame(FMath::GridSnap(InRawSpinBoxValue, GetFrameInputDelta()));
	TrailingDragFilterArmedFrame = GFrameCounter;
}

FFrameNumber SMarkedFrameDetails::GetMinMarkRangeLength() const
{
	// Both hosts edit the focused scene's marks, so its rates are the right ones
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	const UMovieSceneSequence* const FocusedSequence = Sequencer.IsValid() ? Sequencer->GetFocusedMovieSceneSequence() : nullptr;
	const UMovieScene* const FocusedMovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!FocusedMovieScene)
	{
		return FFrameNumber(1);
	}

	return FSequencerMarkedFrameHelper::GetMinMarkRangeLength(*FocusedMovieScene);
}

void SMarkedFrameDetails::OnBeginFrameSliderMovement()
{
	bIsInFrameSliderMovement = true;
	bFrameSliderMovementFromMouseDrag = FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton);

	// Slider drags are batched into a single undo transaction
	if (GEditor && !bIsInFrameSliderTransaction)
	{
		const FText TransactionText = GetEditTransactionText(IsRange());
		FrameSliderTransactionIndex = GEditor->BeginTransaction(TransactionText);
		bIsInFrameSliderTransaction = true;

		// Selection changes are deferred for the duration of the drag, so the live selection can't be
		// trusted once an edit re-sorts the marked frame array. Carry the selection from here instead.
		DeferredDragSelection.Empty();

		if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
		{
			FSequencerSelection& SequencerSelection = Sequencer->GetSelection();
			DeferredDragSelection = SequencerSelection.MarkedFrames.GetSelected().Array();

			// One record for the whole batched drag, so undoing it also restores which marks were
			// selected, including the deferred apply that lands after this transaction closes
			if (UMovieScene* const MovieScene = WeakMovieSceneToModify.Get())
			{
				SequencerSelection.TransactMarkSelection(*Sequencer, *MovieScene);
			}
		}
	}
}

void SMarkedFrameDetails::OnEndFrameEnabledChanged(const ECheckBoxState InCheckState)
{
	const double StartValue = GetStartFrameValue();

	if (InCheckState == ECheckBoxState::Checked)
	{
		// Becoming a mark range. Normalize the range so the end is at or after the start, then expand a zero-length
		// range out to the configured default mark range duration so enabling the end frame always yields a valid range.
		double EndValue = FMath::Max(StartValue, GetEndFrameValue());
		if (EndValue == StartValue)
		{
			const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
			const double DurationTicks = Sequencer.IsValid()
				? static_cast<double>(Sequencer->GetDefaultMarkedFrameRangeDuration().Value) : 1.0;
			EndValue = StartValue + DurationTicks;
		}
		ApplyEndFrame(Private::RoundToFrame(EndValue), /*bInCreateTransaction=*/true, /*bInAllowStructureRefresh=*/true);
	}
	else
	{
		ApplyEndFrame(Private::RoundToFrame(StartValue), /*bInCreateTransaction=*/true, /*bInAllowStructureRefresh=*/true);
	}
}

void SMarkedFrameDetails::OnTextPropertyCommitted(FString FMovieSceneMarkedFrame::* const InTextProperty, const FText& InText, const ETextCommit::Type InCommitType)
{
	const FString NewText = InText.ToString();
	const FMovieSceneMarkedFrame* const EditedMarkedFrame = GetEditedMarkedFramePtr();
	if (EditedMarkedFrame && EditedMarkedFrame->*InTextProperty != NewText)
	{
		// Go through the shared write path so the edit gets the same transaction, notify, and index
		// handling as the frame edits
		ApplyFrameEditLive([InTextProperty, &NewText](FMovieSceneMarkedFrame& InMarkedFrame)
			{
				InMarkedFrame.*InTextProperty = NewText;
			}
			, /*bInCreateTransaction=*/true
			, /*bInAllowStructureRefresh=*/false);
	}

	if (InCommitType == ETextCommit::OnEnter || InCommitType == ETextCommit::OnCleared)
	{
		OnTextCommittedViaEnter.ExecuteIfBound();
	}
}

EActiveTimerReturnType SMarkedFrameDetails::FocusLabelTextBox(const double InCurrentTime, const float InDeltaTime)
{
	// The panel is disabled while the sequence is read-only and cannot take focus. Give up instead of
	// retrying forever and stealing focus whenever it later becomes editable.
	if (!CanEditMarkedFrameIgnoringLock())
	{
		return EActiveTimerReturnType::Stop;
	}

	if (!LabelTextBox.IsValid())
	{
		return EActiveTimerReturnType::Continue;
	}

	// Keep retrying until the focus actually lands - on the first tick the window/widget path may not be
	// focusable yet, in which case SetKeyboardFocus silently fails (and a one-shot SelectAllText would select the
	// text without focus). Only once focus is confirmed do we select the text so the user can type immediately.
	if (!LabelTextBox->HasAnyUserFocusOrFocusedDescendants())
	{
		FSlateApplication::Get().SetKeyboardFocus(LabelTextBox, EFocusCause::SetDirectly);
		return EActiveTimerReturnType::Continue;
	}

	LabelTextBox->SelectAllText();

	return EActiveTimerReturnType::Stop;
}

#if WITH_EDITORONLY_DATA

void SMarkedFrameDetails::ApplyDefaultCustomColorOnEnable(const FName InChangedPropertyName)
{
	if (InChangedPropertyName != GET_MEMBER_NAME_CHECKED(FMovieSceneMarkedFrame, bUseCustomColor))
	{
		return;
	}

	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const USequencerSettings* const SequencerSettings = Sequencer->GetSequencerSettings();
	if (!SequencerSettings)
	{
		return;
	}

	FMovieSceneMarkedFrame* const MarkedFrame = GetEditedMarkedFramePtr();
	if (!MarkedFrame || !MarkedFrame->bUseCustomColor)
	{
		return;
	}

	// Only default the color when the user hasn't picked one yet, so unchecking and re-checking
	// keeps a previously chosen color
	if (MarkedFrame->CustomColor != Private::GetDefaultCustomColor())
	{
		return;
	}

	const UMovieScene* const MovieScene = WeakMovieSceneToModify.Get();
	if (!MovieScene)
	{
		return;
	}

	MarkedFrame->CustomColor = FSequencerMarkedFrameHelper::FindUnusedMarkedFrameColor(*MovieScene, SequencerSettings->GetMarkedFramePresetColors());
}

void SMarkedFrameDetails::AddCustomColorRow(IDetailCategoryBuilder& InCategoryBuilder)
{
	const TAttribute<bool> bColorEnabled = TAttribute<bool>::CreateLambda([this]
		{
			const FMovieSceneMarkedFrame* const MarkedFrame = GetEditedMarkedFramePtr();
			return MarkedFrame && MarkedFrame->bUseCustomColor;
		});

	InCategoryBuilder.AddCustomRow(LOCTEXT("ColorRowFilterText", "Color"))
		.IsEnabled(bColorEnabled)
		// The reset-to-default click only routes to the handler when the row carries a property handle
		.PropertyHandleList({ CustomColorPropertyHandle })
		.OverrideResetToDefault(FResetToDefaultOverride::Create(
			FIsResetToDefaultVisible::CreateSP(this, &SMarkedFrameDetails::IsCustomColorNonDefault),
			FResetToDefaultHandler::CreateSP(this, &SMarkedFrameDetails::ResetCustomColorToDefault)))
		.NameContent()
		[
			CustomColorPropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		[
			SNew(SColorBlock)
				.Color(this, &SMarkedFrameDetails::GetCustomColorValue)
				.ShowBackgroundForAlpha(true)
				.AlphaDisplayMode(EColorBlockAlphaDisplayMode::Separate)
				.OnMouseButtonDown(this, &SMarkedFrameDetails::OnCustomColorMouseDown)
				.Size(FVector2D(70.f, 20.f))
		];
}

bool SMarkedFrameDetails::IsCustomColorNonDefault(const TSharedPtr<IPropertyHandle> InPropertyHandle) const
{
	const FMovieSceneMarkedFrame* const MarkedFrame = GetEditedMarkedFramePtr();
	return MarkedFrame && MarkedFrame->bUseCustomColor && MarkedFrame->CustomColor != Private::GetDefaultCustomColor();
}

void SMarkedFrameDetails::ResetCustomColorToDefault(const TSharedPtr<IPropertyHandle> InPropertyHandle)
{
	if (!CustomColorPropertyHandle.IsValid())
	{
		return;
	}

	// Write through the property handle so the reset runs the same change plumbing as the
	// color picker. NotTransactable because the property system already opened the reset's transaction.
	CustomColorPropertyHandle->SetValueFromFormattedString(Private::GetDefaultCustomColor().ToString(), EPropertyValueSetFlags::NotTransactable);
}

FLinearColor SMarkedFrameDetails::GetCustomColorValue() const
{
	const FMovieSceneMarkedFrame* const MarkedFrame = GetEditedMarkedFramePtr();
	return MarkedFrame ? MarkedFrame->CustomColor : FLinearColor::White;
}

FReply SMarkedFrameDetails::OnCustomColorMouseDown(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	// One picker session at a time. Opening would destroy an existing picker only at end of frame,
	// after this session's transaction had begun, tangling it with the other session's close handler.
	if (bColorPickerOpen || GetColorPicker().IsValid() || InPointerEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	PrePickerCustomColor = GetCustomColorValue();
	bColorPickerCancelled = false;

	if (GEditor && !ColorPickerTransactionIndex.IsSet())
	{
		const FText TransactionText = bIsRange
			? LOCTEXT("EditMarkRangeColorTransaction", "Edit Mark Range Color")
			: LOCTEXT("EditMarkColorTransaction", "Edit Mark Color");
		ColorPickerTransactionIndex = GEditor->BeginTransaction(TransactionText);
	}

	FColorPickerArgs PickerArgs;
	PickerArgs.bUseAlpha = true;
	PickerArgs.bOnlyRefreshOnMouseUp = true;
	PickerArgs.bOnlyRefreshOnOk = false;
	PickerArgs.InitialColor = PrePickerCustomColor;
	PickerArgs.ParentWidget = AsShared();
	PickerArgs.DisplayGamma = TAttribute<float>::Create(TAttribute<float>::FGetter::CreateUObject(GEngine, &UEngine::GetDisplayGamma));
	PickerArgs.OnColorCommitted = FOnLinearColorValueChanged::CreateSP(this, &SMarkedFrameDetails::OnCustomColorPicked);
	PickerArgs.OnColorPickerCancelled = FOnColorPickerCancelled::CreateSP(this, &SMarkedFrameDetails::OnCustomColorPickerCancelled);
	PickerArgs.OnColorPickerWindowClosed = FOnWindowClosed::CreateSP(this, &SMarkedFrameDetails::OnCustomColorPickerClosed);
	if (!OpenColorPicker(PickerArgs))
	{
		// No picker window opened, so the closed callback that ends this transaction will never fire
		if (ColorPickerTransactionIndex.IsSet() && GEditor)
		{
			GEditor->CancelTransaction(ColorPickerTransactionIndex.GetValue());
		}
		ColorPickerTransactionIndex.Reset();

		return FReply::Handled();
	}

	bColorPickerOpen = true;

	return FReply::Handled();
}

void SMarkedFrameDetails::OnCustomColorPicked(const FLinearColor InNewColor)
{
	if (CustomColorPropertyHandle.IsValid())
	{
		// NotTransactable because the picker-session transaction opened in OnCustomColorMouseDown owns undo.
		// InteractiveChange keeps the mid-session commits from refreshing the whole details panel.
		CustomColorPropertyHandle->SetValueFromFormattedString(InNewColor.ToString()
			, EPropertyValueSetFlags::NotTransactable | EPropertyValueSetFlags::InteractiveChange);
	}
}

void SMarkedFrameDetails::OnCustomColorPickerCancelled(const FLinearColor InOriginalColor)
{
	bColorPickerCancelled = true;

	if (CustomColorPropertyHandle.IsValid())
	{
		CustomColorPropertyHandle->SetValueFromFormattedString(PrePickerCustomColor.ToString()
			, EPropertyValueSetFlags::NotTransactable | EPropertyValueSetFlags::InteractiveChange);
	}
}

void SMarkedFrameDetails::OnCustomColorPickerClosed(const TSharedRef<SWindow>& InWindow)
{
	// Re-commit the final color as a finished (non-interactive) change so listeners get a ValueSet
	// event and the property system closes out the interactive sequence. Skipped after a cancel,
	// which already restored the pre-picker color.
	if (!bColorPickerCancelled && CustomColorPropertyHandle.IsValid())
	{
		CustomColorPropertyHandle->SetValueFromFormattedString(GetCustomColorValue().ToString()
			, EPropertyValueSetFlags::NotTransactable);
	}
	bColorPickerOpen = false;

	if (ColorPickerTransactionIndex.IsSet() && GEditor)
	{
		// A cancelled pick already restored the pre-picker color, so the transaction is net-zero
		if (bColorPickerCancelled)
		{
			GEditor->CancelTransaction(ColorPickerTransactionIndex.GetValue());
		}
		else
		{
			GEditor->EndTransaction();
		}
	}
	ColorPickerTransactionIndex.Reset();
	bColorPickerCancelled = false;
}

#endif

void SMarkedFrameDetails::SyncStructDataFromMovieScene()
{
	if (!StructData.IsValid())
	{
		return;
	}

	const UMovieScene* const MovieScene = WeakMovieSceneToModify.Get();
	if (!MovieScene)
	{
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	if (!MarkedFrames.IsValidIndex(MarkedFrameIndex))
	{
		return;
	}

	FMovieSceneMarkedFrame::StaticStruct()->CopyScriptStruct(StructData->GetStructMemory(), &MarkedFrames[MarkedFrameIndex]);
}

void SMarkedFrameDetails::WriteStructDataToMovieScene()
{
	if (!StructData.IsValid())
	{
		return;
	}

	// Not the lock-aware check: the generic rows writing back here (color, determinism fence, sidebar
	// label and comment) stay editable while the marks are locked
	UMovieScene* const MovieScene = WeakMovieSceneToModify.Get();
	if (!FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(MovieScene, /*bInShowError=*/false)
		|| !MovieScene->GetMarkedFrames().IsValidIndex(MarkedFrameIndex))
	{
		return;
	}

	// NotifyPreChange() has already called Modify() for the active transaction. Restore the sort and
	// remap the selection and this panel's index in case the write reordered the array.
	const FMovieSceneMarkedFrame& EditedMarkedFrame = *reinterpret_cast<const FMovieSceneMarkedFrame*>(StructData->GetStructMemory());
	MovieScene->SetMarkedFrame(MarkedFrameIndex, EditedMarkedFrame);

	if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
	{
		const int32 NewMarkedFrameIndex = FSequencerMarkedFrameHelper::SortMarkedFramesAndRemapSelection(*Sequencer, *MovieScene, MarkedFrameIndex);
		if (NewMarkedFrameIndex != INDEX_NONE)
		{
			MarkedFrameIndex = NewMarkedFrameIndex;
		}
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}
}

} // namespace UE::Sequencer

#undef LOCTEXT_NAMESPACE
