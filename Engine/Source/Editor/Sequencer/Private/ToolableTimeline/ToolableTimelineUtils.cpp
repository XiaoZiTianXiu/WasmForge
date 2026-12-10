// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolableTimelineUtils.h"
#include "Channels/MovieSceneChannel.h"
#include "CurveEditor.h"
#include "IKeyArea.h"
#include "Input/Reply.h"
#include "ISequencer.h"
#include "ITimeSlider.h"
#include "Misc/FrameRate.h"
#include "MovieSceneSection.h"
#include "MVVM/CurveEditorExtension.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Sections/MovieSceneKeyExemptionsSection.h"
#include "SequencerSelectedKey.h"
#include "SequencerSettings.h"
#include "ToolableTimeline/Caches/ChannelKeyRangeCache.h"
#include "ToolableTimeline/ToolableTimeline.h"
#include "ToolableTimeline/Widgets/SToolableTimeline.h"

#define LOCTEXT_NAMESPACE "ToolableTimelineUtils"

namespace UE::Sequencer::ToolableTimeline::Utils
{

TSet<FSequencerSelectedKey> KeyRendererResultToSelectedKeys(const TArrayView<const FKeyRenderer::FKeysForModel>& InKeys)
{
	TSet<FSequencerSelectedKey> OutSelectedKeys;

	if (InKeys.IsEmpty())
	{
		return OutSelectedKeys;
	}

	// Reserve once to avoid repeated growth/reserve inside the loop
	int32 TotalKeys = 0;
	for (const FKeyRenderer::FKeysForModel& Result : InKeys)
	{
		TotalKeys += Result.Keys.Num();
	}

	OutSelectedKeys.Reserve(TotalKeys);

	for (const FKeyRenderer::FKeysForModel& Result : InKeys)
	{
		if (Result.Keys.IsEmpty())
		{
			continue;
		}

		const TViewModelPtr<FChannelModel> Channel = Result.Model.ImplicitCast();
		if (!Channel.IsValid())
		{
			continue;
		}

		UMovieSceneSection* const InSectionObject = Channel->GetSection();
		if (!InSectionObject)
		{
			continue;
		}

		for (const FKeyHandle Key : Result.Keys)
		{
			if (Key.IsValid())
			{
				OutSelectedKeys.Emplace(FSequencerSelectedKey(*InSectionObject, Channel, Key));
			}
		}
	}

	return OutSelectedKeys;
}

TOptional<FFrameTime> GetFirstKeyTime(const TSet<FSequencerSelectedKey>& InKeys)
{
	if (InKeys.IsEmpty())
	{
		return TOptional<FFrameTime>();
	}

	const FSequencerSelectedKey FirstKey = InKeys.Array()[0];

	const TViewModelPtr<FChannelModel> ChannelModel = FirstKey.WeakChannel.Pin();
	if (!ChannelModel.IsValid())
	{
		return TOptional<FFrameTime>();
	}

	const TSharedPtr<IKeyArea> KeyArea = ChannelModel->GetKeyArea();
	if (!KeyArea.IsValid())
	{
		return TOptional<FFrameTime>();
	}

	TArray<FKeyHandle> KeyHandles;
	KeyHandles.Add(FirstKey.KeyHandle);

	TArray<FFrameNumber> KeyTimes;
	KeyTimes.SetNumUninitialized(1);
	KeyArea->GetKeyTimes(KeyHandles, KeyTimes);

	return FFrameTime(KeyTimes[0]);
}

bool GetMinMaxKeyRange(const TArray<FFrameNumber>& InKeyTimes, TRange<FFrameNumber>& OutRange)
{
	if (InKeyTimes.IsEmpty())
	{
		return false;
	}

	FFrameNumber MinTime = InKeyTimes[0];
	FFrameNumber MaxTime = InKeyTimes[0];

	for (const FFrameNumber& Time : InKeyTimes)
	{
		MinTime = FMath::Min(MinTime, Time);
		MaxTime = FMath::Max(MaxTime, Time);
	}

	OutRange = TRange<FFrameNumber>(MinTime, MaxTime);

	return MinTime != MaxTime;
}

TSharedPtr<FCurveEditor> GetSequencerCurveEditor(const ISequencer& InSequencer)
{
	const FCurveEditorExtension* const CurveEditorExtension = InSequencer.GetViewModel()->CastDynamic<FCurveEditorExtension>();
	return CurveEditorExtension ? CurveEditorExtension->GetCurveEditor() : nullptr;
}

TRange<FFrameNumber> NormalizeRange(const TRange<FFrameNumber>& InRange)
{
	FFrameNumber StartInclusive;
	FFrameNumber EndExclusive;

	if (!InRange.GetLowerBound().IsOpen())
	{
		StartInclusive = InRange.GetLowerBoundValue();
		if (InRange.GetLowerBound().IsExclusive())
		{
			StartInclusive = StartInclusive + 1;
		}
	}

	if (!InRange.GetUpperBound().IsOpen())
	{
		EndExclusive = InRange.GetUpperBoundValue();
		if (InRange.GetUpperBound().IsInclusive())
		{
			EndExclusive = EndExclusive + 1;
		}
	}
	else
	{
		EndExclusive = StartInclusive + 1;
	}

	if (EndExclusive <= StartInclusive)
	{
		EndExclusive = StartInclusive + 1;
	}

	return TRange<FFrameNumber>(StartInclusive, EndExclusive);
}

TRange<FFrameNumber> MakeChannelKeyQueryRange(const TRange<FFrameNumber>& InRange)
{
	if (InRange.IsEmpty())
	{
		return TRange<FFrameNumber>::Empty();
	}

	TRangeBound<FFrameNumber> LowerBound = InRange.GetLowerBound();
	if (!LowerBound.IsOpen() && LowerBound.IsExclusive())
	{
		LowerBound = TRangeBound<FFrameNumber>::Inclusive(LowerBound.GetValue() + 1);
	}

	TRangeBound<FFrameNumber> UpperBound = InRange.GetUpperBound();
	if (!UpperBound.IsOpen() && UpperBound.IsExclusive())
	{
		UpperBound = TRangeBound<FFrameNumber>::Inclusive(UpperBound.GetValue() - 1);
	}

	if (!LowerBound.IsOpen() && !UpperBound.IsOpen() && UpperBound.GetValue() < LowerBound.GetValue())
	{
		return TRange<FFrameNumber>::Empty();
	}

	return TRange<FFrameNumber>(LowerBound, UpperBound);
}

/** @return The section's key exemption trait when it carries one and the channel resolves, otherwise null */
static const IMovieSceneKeyExemptionsSection* ResolveKeyExemptionsSection(const UMovieSceneSection* const InSection, const FMovieSceneChannel* const InChannel)
{
	// Only sections that carry exempt keys implement the trait. Every other section snaps normally.
	const IMovieSceneKeyExemptionsSection* const ExemptSection = Cast<IMovieSceneKeyExemptionsSection>(InSection);
	return ExemptSection && InChannel ? ExemptSection : nullptr;
}

bool GetKeyExemptionContext(const UMovieSceneSection* const InSection
	, const TSharedPtr<IKeyArea>& InKeyArea
	, const IMovieSceneKeyExemptionsSection*& OutExemptSection
	, const FMovieSceneChannel*& OutChannel)
{
	OutExemptSection = nullptr;
	OutChannel = nullptr;

	if (!InKeyArea.IsValid())
	{
		return false;
	}

	OutChannel = InKeyArea->GetChannel().Get();
	OutExemptSection = ResolveKeyExemptionsSection(InSection, OutChannel);
	if (!OutExemptSection)
	{
		OutChannel = nullptr;
		return false;
	}

	return true;
}

FFrameTime SnapTranslatedKeyTime(const FChannelKeyCache& InKeyCache
	, const FFrameTime& InDeltaTickTime
	, const FFrameRate& InTickResolution
	, const FFrameRate& InDisplayRate)
{
	if (InKeyCache.bExemptFromSnap)
	{
		return InKeyCache.InitialFrameTime + FFrameRate::Snap(InDeltaTickTime, InTickResolution, InDisplayRate);
	}

	return FFrameRate::Snap(InKeyCache.InitialFrameTime + InDeltaTickTime, InTickResolution, InDisplayRate);
}

FFrameTime SnapRetimedKeyTime(const FChannelKeyCache& InKeyCache
	, const FFrameTime& InNewFrameTime
	, const FFrameRate& InTickResolution
	, const FFrameRate& InDisplayRate)
{
	const FFrameTime SnappedTime = FFrameRate::Snap(InNewFrameTime, InTickResolution, InDisplayRate);
	if (!InKeyCache.bExemptFromSnap)
	{
		return SnappedTime;
	}

	const FFrameTime SnappedInitial = FFrameRate::Snap(InKeyCache.InitialFrameTime, InTickResolution, InDisplayRate);

	return SnappedTime + (InKeyCache.InitialFrameTime - SnappedInitial);
}

FString TickFrameToString(const ISequencer& InSequencer
	, const FFrameNumber& InFrame, const bool bInRemoveLeadingZeros, const bool bInUnsigned)
{
	const TSharedPtr<INumericTypeInterface<double>> NumericTypeInterface = InSequencer.GetNumericTypeInterface();
	if (!NumericTypeInterface.IsValid())
	{
		return FString();
	}

	const FString TickFrameString = NumericTypeInterface->ToString(InFrame.Value);

	return CleanTickFrameString(InSequencer, TickFrameString, bInRemoveLeadingZeros, bInUnsigned);
}

FString CleanTickFrameString(const ISequencer& InSequencer
	, const FString& InString, const bool bInRemoveLeadingZeros, const bool bInUnsigned)
{
	FString OutString = InString;

	const bool bIsNegative = !bInUnsigned && OutString.StartsWith(TEXT("-"));

	OutString.ReplaceInline(TEXT("*"), TEXT(""));
	OutString.ReplaceInline(TEXT(" "), TEXT(""));
	OutString.ReplaceInline(TEXT("-"), TEXT(""));

	const USequencerSettings* const SequencerSettings = InSequencer.GetSequencerSettings();
	if (SequencerSettings && bInRemoveLeadingZeros)
	{
		RemoveFrameStringLeadingZeros(InSequencer, OutString);
	}

	if (bIsNegative)
	{
		OutString.InsertAt(0, TEXT("-"));
	}

	return OutString;
}

bool RemoveFrameStringLeadingZeros(const ISequencer& InSequencer, FString& InOutString)
{
	const TSharedPtr<INumericTypeInterface<double>> NumericTypeInterface = InSequencer.GetNumericTypeInterface();
	if (!NumericTypeInterface.IsValid())
	{
		return false;
	}

	const USequencerSettings* const SequencerSettings = InSequencer.GetSequencerSettings();
	if (!SequencerSettings)
	{
		return false;
	}

	bool bChanged = false;

	switch (SequencerSettings->GetTimeDisplayFormat())
	{
	case EFrameNumberDisplayFormats::DropFrameTimecode:
	case EFrameNumberDisplayFormats::NonDropFrameTimecode:
		{
			FString Stripped = InOutString;
			bChanged |= Stripped.ReplaceInline(TEXT("["), TEXT("")) > 0;
			bChanged |= Stripped.ReplaceInline(TEXT("]"), TEXT("")) > 0;

			TArray<FString> Parts;
			Stripped.ParseIntoArray(Parts, TEXT(":"), false);

			while (Parts.Num() > 1 && Parts[0] == TEXT("00"))
			{
				Parts.RemoveAt(0);
				bChanged = true;
			}

			Stripped = FString::Join(Parts, TEXT(":"));
			InOutString = TEXT("[") + Stripped + TEXT("]");
		}
		break;
	default:
	case EFrameNumberDisplayFormats::Frames:
		while (InOutString.StartsWith(TEXT("0")) && InOutString.Len() > 1)
		{
			bChanged |= InOutString.RemoveFromStart(TEXT("0"));
		}
		break;
	case EFrameNumberDisplayFormats::Seconds:
		break;
	}

	return bChanged;
}

TRange<FFrameNumber> MakeTickRangeFromDisplayFrame(const FFrameNumber InDisplayFrame
	, const FFrameRate& InDisplayRate, const FFrameRate& InTickResolution)
{
	const FFrameTime StartTick = FFrameRate::TransformTime(FFrameTime(InDisplayFrame)
		, InDisplayRate, InTickResolution);

	const FFrameTime NextFrameStartTick = FFrameRate::TransformTime(FFrameTime(InDisplayFrame + 1)
		, InDisplayRate, InTickResolution);

	// Both bounds are closed because FMovieSceneChannelData::GetKeys reads an exclusive upper bound as
	// inclusive, which pulled in the key on the first tick of the next frame
	return TRange<FFrameNumber>(
		TRangeBound<FFrameNumber>::Inclusive(StartTick.FloorToFrame()),
		TRangeBound<FFrameNumber>::Inclusive(NextFrameStartTick.FloorToFrame() - 1)
	);
}

TSet<FKeyHandle> GetAllCurveModelKeyHandles(FCurveModel& InCurveModel)
{
	TArray<FKeyHandle> KeyHandles;
	InCurveModel.GetAllKeys(KeyHandles);

	TSet<FKeyHandle> Result;
	for (const FKeyHandle KeyHandle : KeyHandles)
	{
		Result.Add(KeyHandle);
	}

	return Result;
}

TSet<FKeyHandle> GetAllChannelKeyHandles(FMovieSceneChannel& InChannel)
{
	TArray<FKeyHandle> KeyHandles;
	InChannel.GetKeys(TRange<FFrameNumber>::All(), nullptr, &KeyHandles);

	TSet<FKeyHandle> Result;
	for (const FKeyHandle KeyHandle : KeyHandles)
	{
		Result.Add(KeyHandle);
	}

	return Result;
}

bool AreKeyHandleSetsEqual(const TSet<FKeyHandle>& InA, const TSet<FKeyHandle>& InB)
{
	if (InA.Num() != InB.Num())
	{
		return false;
	}

	for (const FKeyHandle KeyHandle : InA)
	{
		if (!InB.Contains(KeyHandle))
		{
			return false;
		}
	}

	return true;
}

bool ShouldUseControlModifierToMoveKeys()
{
	const UToolableTimelineSettings* const Settings = GetDefault<UToolableTimelineSettings>();
	return !Settings || Settings->Settings.bUseControlModifierToMoveKeys;
}

FReply MakeDragCaptureReply(const TSharedRef<SWidget>& InOwnerWidget)
{
	FReply Reply = FReply::Handled().PreventThrottling();

	// Re-capturing releases first, which Slate reports to this widget as a capture loss
	if (!InOwnerWidget->HasMouseCapture())
	{
		Reply.CaptureMouse(InOwnerWidget).UseHighPrecisionMouseMovement(InOwnerWidget);
	}

	return Reply;
}

bool HasTimelineMouseCapture(const FToolableTimeline& InTimeline)
{
	const TSharedPtr<SToolableTimeline> TimelineWidget = InTimeline.GetWidget();
	if (!TimelineWidget.IsValid())
	{
		return false;
	}

	if (TimelineWidget->HasMouseCapture())
	{
		return true;
	}

	const TSharedPtr<ITimeSlider> TimeSliderWidget = TimelineWidget->GetTimeSliderWidget();
	return TimeSliderWidget.IsValid() && TimeSliderWidget->HasMouseCapture();
}

bool IsSwitchChannel(const UMovieSceneSection* const InSection, const FMovieSceneChannel* const InChannel)
{
	const IMovieSceneKeyExemptionsSection* const ExemptSection = ResolveKeyExemptionsSection(InSection, InChannel);
	return ExemptSection && ExemptSection->IsSwitchChannel(InChannel);
}

} // namespace UE::Sequencer::ToolableTimeline::Utils

#undef LOCTEXT_NAMESPACE
