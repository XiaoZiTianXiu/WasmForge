// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Items/NavigationToolMarker.h"
#include "Framework/Application/SlateApplication.h"
#include "ISequencer.h"
#include "Items/NavigationToolSequence.h"
#include "Math/UnrealMathUtility.h"
#include "MovieScene.h"
#include "NavigationTool.h"
#include "NavigationToolScopedSelection.h"
#include "NavigationToolStyle.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneSubSection.h"
#include "SequencerMarkedFrameHelper.h"
#include "SequencerSettings.h"
#include "Styling/StyleColors.h"
#include "Utils/NavigationToolMiscUtils.h"

#define LOCTEXT_NAMESPACE "NavigationToolMarker"

namespace UE::SequenceNavigator
{

using namespace Sequencer;

UE_SEQUENCER_DEFINE_CASTABLE(FNavigationToolMarker)

FNavigationToolMarker::FNavigationToolMarker(INavigationTool& InTool
	, const FNavigationToolViewModelPtr& InParentItem
	, const TSharedPtr<FNavigationToolSequence>& InParentSequenceItem
	, const int32 InMarkedFrameIndex)
	: FNavigationToolItem(InTool, InParentItem)
	, WeakParentSequenceItem(InParentSequenceItem)
	, MarkedFrameIndex(InMarkedFrameIndex)
{
}

bool FNavigationToolMarker::IsItemValid() const
{
	return WeakParentSequenceItem.Pin().IsValid() && MarkedFrameIndex != INDEX_NONE;
}

bool FNavigationToolMarker::IsAllowedInTool() const
{
	const FMovieSceneMarkedFrame* const MarkedFrame = GetMarkedFrame();
	return MarkedFrame && !MarkedFrame->IsRange();
}

ENavigationToolItemViewMode FNavigationToolMarker::GetSupportedViewModes(const INavigationToolView& InToolView) const
{
	return ENavigationToolItemViewMode::ItemTree | ENavigationToolItemViewMode::HorizontalItemList;
}

FText FNavigationToolMarker::GetDisplayName() const
{
	const FMovieSceneMarkedFrame* const MarkedFrame = GetMarkedFrame();
	return MarkedFrame ? FText::FromString(MarkedFrame->Label) : FText::GetEmpty();
}

FText FNavigationToolMarker::GetClassName() const
{
	return FMovieSceneMarkedFrame::StaticStruct()->GetDisplayNameText();
}

FSlateIcon FNavigationToolMarker::GetIcon() const
{
	return FSlateIcon(FNavigationToolStyle::Get().GetStyleSetName(), GetMarkIconName(GetMarkedFrame()));
}

const FSlateBrush* FNavigationToolMarker::GetIconBrush() const
{
	return FNavigationToolStyle::Get().GetBrush(GetMarkIconName(GetMarkedFrame()));
}

FSlateColor FNavigationToolMarker::GetIconColor() const
{
	// A custom color overrides the shared settings color, matching the timeline
	if (const TOptional<FLinearColor> CustomColor = GetCustomColor())
	{
		return CustomColor.GetValue();
	}

	const TOptional<FLinearColor> SettingsColor = GetSettingsMarkedFrameColor();
	return SettingsColor.IsSet() ? FSlateColor(SettingsColor.GetValue()) : FStyleColors::Foreground;
}

FText FNavigationToolMarker::GetIconTooltipText() const
{
	const FMovieSceneMarkedFrame* const MarkedFrame = GetMarkedFrame();
	return MarkedFrame ? FText::FromString(MarkedFrame->Label) : FText::GetEmpty();
}

bool FNavigationToolMarker::IsSelected(const FNavigationToolScopedSelection& InSelection) const
{
	return InSelection.IsSelected(GetParentSequence(), MarkedFrameIndex);
}

void FNavigationToolMarker::Select(FNavigationToolScopedSelection& InSelection) const
{
	InSelection.Select(GetParentSequence(), MarkedFrameIndex);
}

void FNavigationToolMarker::OnSelect()
{
	FNavigationToolItem::OnSelect();
}

void FNavigationToolMarker::OnDoubleClick()
{
	UMovieSceneSequence* const Sequence = GetParentSequence();
	if (!Sequence)
	{
		return;
	}

	const FMovieSceneMarkedFrame* const MarkedFrame = GetMarkedFrame();
	if (!MarkedFrame)
	{
		return;
	}

	FocusSequence(Tool, *Sequence, *MarkedFrame);
}

FNavigationToolItemId FNavigationToolMarker::CalculateItemId() const
{
	const TSharedPtr<FNavigationToolSequence> ParentSequenceItem = WeakParentSequenceItem.Pin();
	check(ParentSequenceItem.IsValid());

	FString MarkId = GetItemIdPrefix();

	FNavigationToolItemId::AddSeparatedSegment(MarkId, FString::FromInt(MarkedFrameIndex));

	return FNavigationToolItemId(GetParent()
		, ParentSequenceItem->GetSequence()
		, ParentSequenceItem->GetSubSection()
		, ParentSequenceItem->GetSubSectionIndex()
		, MarkId);
}

FString FNavigationToolMarker::GetItemIdPrefix() const
{
	return TEXT("Mark");
}

bool FNavigationToolMarker::CanDelete() const
{
	return CanEdit();
}

bool FNavigationToolMarker::IsReadOnly() const
{
	// Not the lock-aware check: the marks lock only blocks frame moves, which the time columns and
	// ModifyMarkedFrameTime gate themselves
	return !CanEditMarkedFrameIgnoringLock();
}

bool FNavigationToolMarker::Delete()
{
	if (!IsItemValid())
	{
		return false;
	}

	UMovieScene* const MovieScene = GetParentMovieScene();
	if (!MovieScene)
	{
		return false;
	}

	if (!FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(MovieScene, /*bInShowError=*/false))
	{
		return false;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	if (!MarkedFrames.IsValidIndex(MarkedFrameIndex))
	{
		return false;
	}

	const FMovieSceneMarkedFrame& MarkedFrame = MarkedFrames[MarkedFrameIndex];
	const FText TransactionText = MarkedFrame.IsRange()
		? LOCTEXT("DeleteMarkRangeContext", "Delete Mark Range")
		: LOCTEXT("DeleteMarkContext", "Delete Mark");

	const FScopedTransaction Transaction(TransactionText);

	MovieScene->Modify();
	MovieScene->DeleteMarkedFrame(MarkedFrameIndex);

	// Deleting shifts every mark index after the deleted one, so the timeline's index-based mark
	// selection no longer names the marks the user selected. Empty it like the Sequencer delete surfaces do.
	if (const TSharedPtr<ISequencer> Sequencer = Tool.GetSequencer())
	{
		FSequencerMarkedFrameHelper::EmptyMarkedFrameSelection(*Sequencer, *MovieScene);

		// The notify lets the marked frame details panels re-resolve their shifted mark indices
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	}

	return true;
}

bool FNavigationToolMarker::CanRename() const
{
	if (!IsItemValid())
	{
		return false;
	}

	const TSharedPtr<FNavigationToolSequence> ParentSequenceItem = WeakParentSequenceItem.Pin();
	if (!ParentSequenceItem.IsValid())
	{
		return false;
	}

	const UMovieScene* const MovieScene = ParentSequenceItem->GetSequenceMovieScene();
	if (!MovieScene)
	{
		return false;
	}

	return MovieScene->CanModify() && CanEditMarkedFrameIgnoringLock();
}

void FNavigationToolMarker::Rename(const FText& InNewName)
{
	const FMovieSceneMarkedFrame* const MarkedFrame = GetMarkedFrame();
	const FString NewNameString = InNewName.ToString();

	if (!MarkedFrame || NewNameString.Equals(MarkedFrame->Label, ESearchCase::CaseSensitive))
	{
		return;
	}

	const FText TransactionText = MarkedFrame->IsRange()
		? LOCTEXT("RenameMarkRangeTransaction", "Rename Mark Range")
		: LOCTEXT("RenameTransaction", "Rename Mark");

	ModifyMarkedFrame(TransactionText
		, [NewNameString](FMovieSceneMarkedFrame& InMarkedFrame)
		{
			InMarkedFrame.Label = NewNameString;
		});
}

FFrameNumber FNavigationToolMarker::GetInTime() const
{
	const FMovieSceneMarkedFrame* const MarkedFrame = GetMarkedFrame();
	return MarkedFrame ? MarkedFrame->GetStartFrame() : 0;
}

void FNavigationToolMarker::HealStuckInteractiveEdit()
{
	if (InteractiveEditState == EInteractiveEditState::None)
	{
		return;
	}

	// A bracket is stuck when its opening widget died without its EndInteractiveEdit, or when a mouse-drag
	// bracket outlived its drag, because a capture loss skips OnEndSliderMovement. Keyboard spins hold the
	// bracket with no mouse button pressed, so only mouse-drag brackets use the button test.
	// Slate empties the pressed-button set before routing the mouse-up, so a release commit arrives
	// buttonless while the drag still holds capture. Heal only once the capture is gone too.
	const bool bOwnerWidgetDied = !InteractiveEditOwnerWidget.IsValid();
	FSlateApplication& SlateApplication = FSlateApplication::Get();
	const bool bMouseDragEnded = InteractiveEditState == EInteractiveEditState::MouseDrag
		&& !SlateApplication.GetPressedMouseButtons().Contains(EKeys::LeftMouseButton)
		&& !SlateApplication.HasUserMouseCapture(FSlateApplication::CursorUserIndex);
	if (bOwnerWidgetDied || bMouseDragEnded)
	{
		EndInteractiveEdit();
	}
}

void FNavigationToolMarker::ModifyMarkedFrame(const FText& InTransactionText, const TFunctionRef<void(FMovieSceneMarkedFrame&)>& InMutate)
{
	const TSharedPtr<ISequencer> Sequencer = Tool.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	UMovieScene* const MovieScene = GetParentMovieScene();
	if (!MovieScene)
	{
		return;
	}

	// Not the lock-aware check: rename and color edits arriving here must still commit while the marks
	// are locked. Frame moves are gated by ModifyMarkedFrameTime.
	if (!FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(MovieScene, /*bInShowError=*/false))
	{
		return;
	}

	FMovieSceneMarkedFrame* const MarkedFrame = GetMarkedFrame();
	if (!MarkedFrame)
	{
		return;
	}

	// Self-heal a stuck bracket
	HealStuckInteractiveEdit();

	const FScopedTransaction Transaction(InTransactionText);

	MovieScene->Modify();

	const int32 PreviousMarkedFrameIndex = MarkedFrameIndex;
	const bool bWasRange = MarkedFrame->IsRange();

	// Write through UMovieScene::SetMarkedFrame rather than mutating in place, so the marked-frame-changed
	// event fires for this edit like it does for every other editing surface
	FMovieSceneMarkedFrame EditedMarkedFrame = *MarkedFrame;
	InMutate(EditedMarkedFrame);
	MovieScene->SetMarkedFrame(MarkedFrameIndex, EditedMarkedFrame);
	MarkedFrameIndex = FSequencerMarkedFrameHelper::SortMarkedFramesAndRemapSelection(*Sequencer, *MovieScene, MarkedFrameIndex);
	if (MarkedFrameIndex == INDEX_NONE)
	{
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
		return;
	}

	const bool bIsRange = MovieScene->GetMarkedFrames()[MarkedFrameIndex].IsRange();
	const bool bNeedsRebuild = bWasRange != bIsRange || PreviousMarkedFrameIndex != MarkedFrameIndex;

	// While a column gesture is in progress, defer the re-key and structural rebuild, because rebuilding
	// destroys the editing widget (and its open transaction) mid-gesture. EndInteractiveEdit flushes.
	if (InteractiveEditState != EInteractiveEditState::None)
	{
		bPendingInteractiveRekey |= bNeedsRebuild;
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		return;
	}

	// Re-key this item in the tool's item map. Item IDs encode the marked frame index, so a reorder leaves the
	// item registered under its old index and the structural rebuild below would reuse it for the wrong mark.
	if (PreviousMarkedFrameIndex != MarkedFrameIndex)
	{
		RecalculateItemId();
	}

	// Rebuild when the edited mark changes its item type or sorted index. Navigator item IDs and data access
	// are index-based, so the other items affected by a reorder must be rebuilt as well.
	const EMovieSceneDataChangeType ChangeType = bNeedsRebuild
		? EMovieSceneDataChangeType::MovieSceneStructureItemsChanged : EMovieSceneDataChangeType::TrackValueChanged;
	Sequencer->NotifyMovieSceneDataChanged(ChangeType);
}

TOptional<FFrameNumber> FNavigationToolMarker::GetSliderClampMinRangeLength(const UMovieScene& InMovieScene) const
{
	return InteractiveEditState != EInteractiveEditState::None
		? TOptional<FFrameNumber>(FSequencerMarkedFrameHelper::GetMinMarkRangeLength(InMovieScene))
		: TOptional<FFrameNumber>();
}

void FNavigationToolMarker::SetInTime(const FFrameNumber& InTime)
{
	const FMovieSceneMarkedFrame* const MarkedFrame = GetMarkedFrame();
	if (!MarkedFrame)
	{
		return;
	}

	const FText TransactionText = MarkedFrame->IsRange()
		? LOCTEXT("SetMarkRangeStartTimeTransaction", "Set Mark Range Start Time")
		: LOCTEXT("SetMarkStartTimeTransaction", "Set Mark Start Time");

	ModifyMarkedFrameTime(InTime, MarkedFrame->GetStartFrame(), TransactionText
		, [InTime](FMovieSceneMarkedFrame& InMarkedFrame, const bool bInIsSliderMovement, const FFrameNumber InMinRangeLength)
		{
			if (InMarkedFrame.IsRange())
			{
				const FFrameNumber EndFrame = InMarkedFrame.GetEndFrame();
				const FFrameNumber NewStart = bInIsSliderMovement ? FMath::Min(InTime, EndFrame - InMinRangeLength) : InTime;
				InMarkedFrame.SetRange(NewStart, EndFrame);
			}
			else
			{
				InMarkedFrame.SetRangeStartAndEnd(InTime);
			}
		});
}

void FNavigationToolMarker::ModifyMarkedFrameTime(const FFrameNumber& InTime, const FFrameNumber InCurrentTime
	, const FText& InTransactionText, const TFunctionRef<void(FMovieSceneMarkedFrame&, bool, FFrameNumber)>& InMutate)
{
	if (InTime == InCurrentTime)
	{
		return;
	}

	// Frame moves are the one edit the marks lock blocks
	if (!CanEditMarkedFrame())
	{
		return;
	}

	const UMovieScene* const MovieScene = GetParentMovieScene();
	if (!MovieScene)
	{
		return;
	}

	// Self-heal a stuck bracket before capturing the slider clamp, so the first typed commit after a
	// stuck gesture passes through unclamped instead of being treated as slider movement. The heal in
	// ModifyMarkedFrame runs only after the capture.
	HealStuckInteractiveEdit();

	const TOptional<FFrameNumber> SliderClampLength = GetSliderClampMinRangeLength(*MovieScene);
	const bool bIsSliderMovement = SliderClampLength.IsSet();
	const FFrameNumber MinRangeLength = SliderClampLength.Get(FFrameNumber(0));

	ModifyMarkedFrame(InTransactionText, [&InMutate, bIsSliderMovement, MinRangeLength](FMovieSceneMarkedFrame& InMarkedFrame)
		{
			InMutate(InMarkedFrame, bIsSliderMovement, MinRangeLength);
		});
}

TOptional<FColor> FNavigationToolMarker::GetColor() const
{
	const FMovieSceneMarkedFrame* const MarkedFrame = GetMarkedFrame();
	if (!MarkedFrame)
	{
		return TOptional<FColor>();
	}

	if (MarkedFrame->bUseCustomColor)
	{
		return MarkedFrame->CustomColor.ToFColor(/*bSRGB=*/true);
	}

	// Fall back to the shared settings color so the swatch always shows the mark's effective color
	return GetSettingsMarkColor();
}

TOptional<FColor> FNavigationToolMarker::GetSettingsMarkColor() const
{
	const TOptional<FLinearColor> SettingsColor = GetSettingsMarkedFrameColor();
	if (!SettingsColor.IsSet())
	{
		return TOptional<FColor>();
	}

	return SettingsColor.GetValue().ToFColor(/*bSRGB=*/true);
}

TOptional<FLinearColor> FNavigationToolMarker::GetSettingsMarkedFrameColor() const
{
	const TSharedPtr<ISequencer> Sequencer = Tool.GetSequencer();
	const USequencerSettings* const SequencerSettings = Sequencer.IsValid() ? Sequencer->GetSequencerSettings() : nullptr;
	if (!SequencerSettings)
	{
		return TOptional<FLinearColor>();
	}

	return SequencerSettings->GetMarkedFrameColor();
}

void FNavigationToolMarker::SetColor(const TOptional<FColor>& InColor)
{
	if (!InColor.IsSet())
	{
		return;
	}

	const FColor NewColorValue = InColor.GetValue();

	// The color picker edits RGB only (bUseAlpha is false) and commits opaque alpha, while the settings
	// and stored colors carry meaningful alpha. Compare RGB so equal colors register as equal.
	auto EqualsIgnoringAlpha = [](const FColor& InA, const FColor& InB)
	{
		return InA.R == InB.R && InA.G == InB.G && InA.B == InB.B;
	};

	// Writing the shared settings color returns the mark to tracking it. A cancelled picker restores
	// the pre-picker effective color, so a mark that was tracking the settings color resumes tracking
	// instead of being pinned custom at that value.
	const TOptional<FColor> SettingsColor = GetSettingsMarkColor();
	const bool bNewUseCustomColor = !SettingsColor.IsSet() || !EqualsIgnoringAlpha(NewColorValue, SettingsColor.GetValue());

	const FMovieSceneMarkedFrame* const MarkedFrame = GetMarkedFrame();

	// Skip no-op writes so a cancelled picker that changed nothing doesn't flag the mark as
	// custom-colored. The tracking state must match too, so picking the settings color on a mark
	// pinned custom at that same value still returns it to tracking.
	const TOptional<FColor> CurrentColor = GetColor();
	const FColor CurrentColorValue = CurrentColor.Get(NewColorValue);
	if (CurrentColor.IsSet() && EqualsIgnoringAlpha(CurrentColorValue, NewColorValue)
		&& (!MarkedFrame || MarkedFrame->bUseCustomColor == bNewUseCustomColor))
	{
		return;
	}

	const FText TransactionText = MarkedFrame && MarkedFrame->IsRange()
		? LOCTEXT("EditMarkRangeColorTransaction", "Edit Mark Range Color")
		: LOCTEXT("EditMarkColorTransaction", "Edit Mark Color");

	// The color picker edits RGB only and commits opaque alpha. Preserve the mark's current effective
	// alpha so a Navigator-picked color renders with the same translucency as every other mark color.
	FLinearColor NewColor = FLinearColor::FromSRGBColor(NewColorValue);
	if (CurrentColor.IsSet())
	{
		NewColor.A = CurrentColorValue.A / 255.f;
	}

	ModifyMarkedFrame(TransactionText, [&NewColor, bNewUseCustomColor](FMovieSceneMarkedFrame& InMarkedFrame)
		{
			InMarkedFrame.bUseCustomColor = bNewUseCustomColor;
			InMarkedFrame.CustomColor = NewColor;
		});
}

int32 FNavigationToolMarker::GetMarkedFrameIndex() const
{
	return MarkedFrameIndex;
}

void FNavigationToolMarker::BeginInteractiveEdit(const TSharedPtr<SWidget>& InOwnerWidget)
{
	const bool bFromMouseDrag = FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton);
	InteractiveEditState = bFromMouseDrag ? EInteractiveEditState::MouseDrag : EInteractiveEditState::KeyboardSpin;
	InteractiveEditOwnerWidget = InOwnerWidget;
}

void FNavigationToolMarker::EndInteractiveEdit()
{
	InteractiveEditState = EInteractiveEditState::None;
	InteractiveEditOwnerWidget = nullptr;

	if (!bPendingInteractiveRekey)
	{
		return;
	}

	// Flush the re-key and rebuild deferred by ModifyMarkedFrame while the edit was in progress
	bPendingInteractiveRekey = false;
	RecalculateItemId();

	const TSharedPtr<ISequencer> Sequencer = Tool.GetSequencer();
	if (Sequencer.IsValid())
	{
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	}
}

bool FNavigationToolMarker::CanEditMarkedFrame() const
{
	return FSequencerMarkedFrameHelper::CanEditMarkedFrames(GetParentMovieScene(), /*bInShowError=*/false);
}

bool FNavigationToolMarker::CanEditMarkedFrameIgnoringLock() const
{
	return FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(GetParentMovieScene(), /*bInShowError=*/false);
}

FMovieSceneMarkedFrame* FNavigationToolMarker::GetMarkedFrame() const
{
	if (!IsItemValid())
	{
		return nullptr;
	}

	UMovieScene* const MovieScene = GetParentMovieScene();
	if (!MovieScene)
	{
		return nullptr;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	if (!MarkedFrames.IsValidIndex(MarkedFrameIndex))
	{
		return nullptr;
	}

	return const_cast<FMovieSceneMarkedFrame*>(&MarkedFrames[MarkedFrameIndex]);
}

UMovieSceneSequence* FNavigationToolMarker::GetParentSequence() const
{
	const TSharedPtr<FNavigationToolSequence> ParentSequenceItem = WeakParentSequenceItem.Pin();
	return ParentSequenceItem.IsValid() ? ParentSequenceItem->GetSequence() : nullptr;
}

UMovieScene* FNavigationToolMarker::GetParentMovieScene() const
{
	const TSharedPtr<FNavigationToolSequence> ParentSequenceItem = WeakParentSequenceItem.Pin();
	return ParentSequenceItem.IsValid() ? ParentSequenceItem->GetSequenceMovieScene() : nullptr;
}

FName FNavigationToolMarker::GetMarkIconName(const FMovieSceneMarkedFrame* const InMarkedFrame)
{
	return (InMarkedFrame && InMarkedFrame->IsRange()) ? TEXT("Item.MarkerRange.Icon") : TEXT("Item.Marker.Icon");
}

TOptional<FLinearColor> FNavigationToolMarker::GetCustomColor() const
{
	const FMovieSceneMarkedFrame* const MarkedFrame = GetMarkedFrame();
	return (MarkedFrame && MarkedFrame->bUseCustomColor) ? MarkedFrame->CustomColor : TOptional<FLinearColor>();
}

} // namespace UE::SequenceNavigator

#undef LOCTEXT_NAMESPACE
