// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerCurveEditorObject.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "MVVM/CurveEditorExtension.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/OutlinerViewModel.h"
#include "MVVM/Extensions/IOutlinerExtension.h"
#include "MVVM/Extensions/ITopLevelChannelHolderExtension.h"
#include "MVVM/ViewModels/TrackModel.h"
#include "Tree/CurveEditorTree.h"
#include "Tree/SCurveEditorTree.h"
#include "IKeyArea.h"
#include "ISequencer.h"
#include "CurveEditor.h"
#include "CurveEditorTypes.h"
#include "CurveModel.h"
#include "Channels/MovieSceneBoolChannel.h"
#include "Channels/MovieSceneByteChannel.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Channels/MovieSceneIntegerChannel.h"
#include "Channels/MovieSceneTimeWarpChannel.h"
#include "Editor.h"
#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "Filters/CurveEditorFilterBase.h"
#include "MovieSceneSection.h"
#include "MovieSceneTimeHelpers.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneParticleSection.h"
#include "Modification/Utils/ScopedCurveChange.h"
#include "Modification/Utils/ScopedSelectionChange.h"
#include "Modification/Keys/CurveChangeDiff.h"
#include "Misc/Change.h"
#include "Misc/ITransaction.h"
#include "Misc/Optional.h"
#include "SCurveEditorPanel.h"
#include "SequencerScriptingAccess.h"

//For custom colors on channels, stored in editor pref's
#include "CurveEditorSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SequencerCurveEditorObject)

TSharedPtr<FCurveEditor> USequencerCurveEditorObject::GetCurveEditorOrRaise(const TCHAR* InOperation, const bool bInRequireOpen) const
{
	using namespace UE::SequencerScripting;

	if (!CurrentSequencer.IsValid())
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("%s requires an active Sequencer"), InOperation));
		return nullptr;
	}

	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditor();
	if (!CurveEditor.IsValid() || !CurveEditor->GetPanel().IsValid())
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("%s requires a Sequencer with a Curve Editor"), InOperation));
		return nullptr;
	}

	if (bInRequireOpen && !IsCurveEditorOpen())
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("%s requires the Curve Editor to be open"), InOperation));
		return nullptr;
	}

	return CurveEditor;
}

/** The panel view identifier behind a scripted view mode */
static ECurveEditorViewID ToCurveEditorViewID(const ESequencerCurveEditorViewMode InViewMode)
{
	switch (InViewMode)
	{
	case ESequencerCurveEditorViewMode::Stacked:
		return ECurveEditorViewID::Stacked;
	case ESequencerCurveEditorViewMode::Normalized:
		return ECurveEditorViewID::Normalized;
	default:
		return ECurveEditorViewID::Absolute;
	}
}

/** The scripted view mode behind a panel view identifier, unset for a custom or combined identifier */
static TOptional<ESequencerCurveEditorViewMode> ToSequencerCurveEditorViewMode(const ECurveEditorViewID InViewID)
{
	switch (InViewID)
	{
	case ECurveEditorViewID::Absolute:
		return ESequencerCurveEditorViewMode::Absolute;
	case ECurveEditorViewID::Stacked:
		return ESequencerCurveEditorViewMode::Stacked;
	case ECurveEditorViewID::Normalized:
		return ESequencerCurveEditorViewMode::Normalized;
	default:
		return TOptional<ESequencerCurveEditorViewMode>();
	}
}

TSharedPtr<FCurveEditor> USequencerCurveEditorObject::GetCurveEditor() const
{
	using namespace UE::Sequencer;
	if (CurrentSequencer.IsValid())
	{
		const TSharedPtr<FSequencerEditorViewModel> SequencerViewModel = CurrentSequencer.Pin()->GetViewModel();
		if (FCurveEditorExtension* CurveEditorExtension = SequencerViewModel->CastDynamic<FCurveEditorExtension>())
		{
			return (CurveEditorExtension->GetCurveEditor());
		}
	}
	return nullptr;
}

void USequencerCurveEditorObject::OpenCurveEditor()
{
	using namespace UE::Sequencer;
	if (CurrentSequencer.IsValid())
	{
		const TSharedPtr<FSequencerEditorViewModel> SequencerViewModel = CurrentSequencer.Pin()->GetViewModel();
		if (FCurveEditorExtension* CurveEditorExtension = SequencerViewModel->CastDynamic<FCurveEditorExtension>())
		{
			CurveEditorExtension->OpenCurveEditor();
		}
	}
}

bool USequencerCurveEditorObject::IsCurveEditorOpen() const
{
	using namespace UE::Sequencer;
	if (CurrentSequencer.IsValid())
	{
		const TSharedPtr<FSequencerEditorViewModel> SequencerViewModel = CurrentSequencer.Pin()->GetViewModel();
		if (const FCurveEditorExtension* CurveEditorExtension = SequencerViewModel->CastDynamic<FCurveEditorExtension>())
		{
			return CurveEditorExtension->IsCurveEditorOpen();
		}
	}
	return false;
}

void USequencerCurveEditorObject::CloseCurveEditor()
{
	using namespace UE::Sequencer;
	if (CurrentSequencer.IsValid())
	{
		const TSharedPtr<FSequencerEditorViewModel> SequencerViewModel = CurrentSequencer.Pin()->GetViewModel();
		if (FCurveEditorExtension* CurveEditorExtension = SequencerViewModel->CastDynamic<FCurveEditorExtension>())
		{
			CurveEditorExtension->CloseCurveEditor();
		}
	}
}

TArray<FSequencerChannelProxy> USequencerCurveEditorObject::GetChannelsWithSelectedKeys()
{
	TArray<FSequencerChannelProxy> OutSelectedChannels;
	TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditor();
	if (CurrentSequencer.IsValid() && CurveEditor.IsValid())
	{
		const TMap<FCurveModelID, FKeyHandleSet>& SelectionKeyMap = CurveEditor->Selection.GetAll();

		for (const TPair<FCurveModelID, FKeyHandleSet>& Pair : SelectionKeyMap)
		{
			if (const FCurveModel* Curve = CurveEditor->FindCurve(Pair.Key))
			{
				if (UMovieSceneSection* Section = Curve->GetOwningObjectOrOuter<UMovieSceneSection>())
				{
					FName ChannelName = Curve->GetChannelName();
					FSequencerChannelProxy ChannelProxy(ChannelName,Section);
					OutSelectedChannels.Add(ChannelProxy);

				}
			}
		}
	}
	return OutSelectedChannels;
}

TArray<int32> USequencerCurveEditorObject::GetSelectedKeys(const FSequencerChannelProxy& ChannelProxy)
{
	TArray<int32> SelectedKeys;
	TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditor();
	if (CurrentSequencer.IsValid() && CurveEditor.IsValid())
	{
		const TMap<FCurveModelID, FKeyHandleSet>& SelectionKeyMap = CurveEditor->Selection.GetAll();

		for (const TPair<FCurveModelID, FKeyHandleSet>& Pair : SelectionKeyMap)
		{
			if (const FCurveModel* Curve = CurveEditor->FindCurve(Pair.Key))
			{
				if (UMovieSceneSection* Section = Curve->GetOwningObjectOrOuter<UMovieSceneSection>())
				{
					if (Section == ChannelProxy.Section)
					{
						if (FMovieSceneChannel* MovieSceneChannel = UMovieSceneSectionExtensions::GetMovieSceneChannel(Section, ChannelProxy.ChannelName))
						{
							TArrayView<const FKeyHandle> HandleArray = Pair.Value.AsArray();
							for (FKeyHandle Key : HandleArray)
							{
								int32 Index = MovieSceneChannel->GetIndex(Key);
								if (Index != INDEX_NONE)
								{
									SelectedKeys.Add(Index);
								}
							}
						}
					}
				}
			}
		}
	}
	return SelectedKeys;
}

void USequencerCurveEditorObject::EmptySelection()
{
	TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditor();
	if (CurrentSequencer.IsValid() && CurveEditor.IsValid())
	{
		FCurveEditorSelection& Selection = CurveEditor->Selection;
		Selection.Clear();

		// FCurveEditorSelection::Clear() skips a selection whose curves hold no keys. A curve is left like that once its
		// selected keys have all been replaced by keys at other times, and it still counts as selected for the buffered
		// curve calls, so it is taken out here.
		TArray<FCurveModelID> LeftoverCurves;
		Selection.GetAll().GenerateKeyArray(LeftoverCurves);
		for (const FCurveModelID& LeftoverCurve : LeftoverCurves)
		{
			Selection.Remove(LeftoverCurve);
		}
	}
}

void USequencerCurveEditorObject::SetViewMode(const ESequencerCurveEditorViewMode ViewMode)
{
	if (const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("SetViewMode"), false))
	{
		CurveEditor->GetPanel()->SetViewMode(ToCurveEditorViewID(ViewMode));
	}
}

ESequencerCurveEditorViewMode USequencerCurveEditorObject::GetViewMode() const
{
	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("GetViewMode"), false);
	if (!CurveEditor.IsValid())
	{
		return ESequencerCurveEditorViewMode::Absolute;
	}

	const TOptional<ESequencerCurveEditorViewMode> ViewMode = ToSequencerCurveEditorViewMode(CurveEditor->GetPanel()->GetViewMode());
	if (!ViewMode.IsSet())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("GetViewMode found a view mode that is not Absolute, Stacked or Normalized"));
		return ESequencerCurveEditorViewMode::Absolute;
	}

	return ViewMode.GetValue();
}

void USequencerCurveEditorObject::FrameAll()
{
	if (const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("FrameAll"), true))
	{
		CurveEditor->ZoomToFitAll();
	}
}

void USequencerCurveEditorObject::FrameSelection()
{
	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("FrameSelection"), true);
	if (!CurveEditor.IsValid())
	{
		return;
	}

	if (CurveEditor->GetSelection().Count() == 0)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("FrameSelection requires selected keys"));
		return;
	}

	CurveEditor->ZoomToFitSelection();
}

void USequencerCurveEditorObject::BufferCurves()
{
	using namespace UE::SequencerScripting;

	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("BufferCurves"), true);
	if (!CurveEditor.IsValid())
	{
		return;
	}

	const TSet<FCurveModelID> Selection = CurveEditor->GetSelectionFromTreeAndKeys();
	if (Selection.IsEmpty())
	{
		RaiseScriptingChannelError(TEXT("BufferCurves requires selected curves"));
		return;
	}

	TSet<FString> CurveNames;
	for (const FCurveModelID& CurveID : Selection)
	{
		const FCurveModel* const TargetCurve = CurveEditor->FindCurve(CurveID);
		if (!TargetCurve)
		{
			RaiseScriptingChannelError(TEXT("BufferCurves found a selected curve that no longer exists"));
			return;
		}

		const FString CurveName = TargetCurve->GetLongDisplayName().ToString();

		// FCurveEditor::AddBufferedCurves only logs a warning and skips a curve whose CreateBufferedCurveCopy() returns
		// null, so a selection containing one would otherwise buffer nothing for it while this call still reports
		// success. This runs before the owner check because an event channel curve has no owning object to check.
		if (!TargetCurve->CreateBufferedCurveCopy())
		{
			RaiseScriptingChannelError(FString::Printf(
				TEXT("BufferCurves cannot buffer '%s', which does not support buffering"), *CurveName));
			return;
		}

		UObject* const OwningObject = TargetCurve->GetOwningObjectOrOuter<UMovieSceneSection>();
		if (!CheckObjectAccessForScripting(OwningObject ? OwningObject : TargetCurve->GetOwningObject(), false, TEXT("A readable curve owner is required")))
		{
			return;
		}

		// FCurveEditor::AddBufferedCurves keeps one buffered curve per long display name, so a second selected curve of
		// the same name would replace the first while this call still reports success. Sequencer builds the name from
		// the binding, track and channel, so the curves of two sections on one track share it.
		bool bIsNameAlreadySelected = false;
		CurveNames.Add(CurveName, &bIsNameAlreadySelected);
		if (bIsNameAlreadySelected)
		{
			RaiseScriptingChannelError(FString::Printf(
				TEXT("BufferCurves cannot buffer several selected curves named '%s', since the buffer keeps one curve per name"), *CurveName));
			return;
		}
	}

	CurveEditor->AddBufferedCurves(Selection);
}

void USequencerCurveEditorObject::ApplyBufferedCurves()
{
	ApplyOrSwapBufferedCurves(TEXT("ApplyBufferedCurves"), false);
}

void USequencerCurveEditorObject::SwapBufferedCurves()
{
	ApplyOrSwapBufferedCurves(TEXT("SwapBufferedCurves"), true);
}

/**
 * Where a channel sits in its section's channel proxy. A channel handle stops working once the section rebuilds its
 * proxy, so the channel is found again from this each time it is needed.
 */
struct FSectionChannelSlot
{
	FName TypeName;
	int32 Index = INDEX_NONE;
	FName Name;
};

/** The channel in a slot of a section, or an invalid handle when that slot does not hold the named channel */
static FMovieSceneChannelHandle FindSectionChannel(UMovieSceneSection* const InSection, const FSectionChannelSlot& InSlot)
{
	FMovieSceneChannelProxy& ChannelProxy = InSection->GetChannelProxy();
	const FMovieSceneChannelEntry* const Entry = ChannelProxy.FindEntry(InSlot.TypeName);
	if (!Entry)
	{
		return FMovieSceneChannelHandle();
	}

	const TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry->GetMetaData();
	if (!MetaData.IsValidIndex(InSlot.Index) || MetaData[InSlot.Index].Name != InSlot.Name)
	{
		return FMovieSceneChannelHandle();
	}

	return ChannelProxy.MakeHandle(InSlot.TypeName, InSlot.Index);
}

/** A section channel that one of the selected curves edits */
struct FSelectedSectionChannel
{
	UMovieSceneSection* Section = nullptr;
	FSectionChannelSlot Slot;
};

/**
 * Grow a section to cover the last key of one of its channels. FChannelCurveModel::AddKeys only grows a section
 * to the earliest key it adds, so later keys a buffered curve holds past the end would otherwise sit outside the
 * section's range.
 */
static void ExpandSectionToLastKey(const FSelectedSectionChannel& InChannel)
{
	UMovieSceneSection* const Section = InChannel.Section;
	const FMovieSceneChannelHandle ChannelHandle = FindSectionChannel(Section, InChannel.Slot);
	const FMovieSceneChannel* const Channel = ChannelHandle.Get();
	const FMovieSceneChannelMetaData* const MetaData = ChannelHandle.GetMetaData();
	if (!Channel || !MetaData)
	{
		return;
	}

	const TRange<FFrameNumber> KeyRange = Channel->ComputeEffectiveRange();
	if (!KeyRange.IsEmpty() && KeyRange.HasUpperBound())
	{
		const FFrameNumber LastKeyFrame = UE::MovieScene::DiscreteExclusiveUpper(KeyRange) - 1;
		Section->ExpandToFrame(LastKeyFrame + MetaData->GetOffsetTime(Section));
	}
}

/** Puts what it captured back on the channel it is given, doing nothing when that channel has changed type */
using FChannelRestorer = TFunction<void(const FMovieSceneChannelHandle&)>;

/** A restorer for a channel's current default value, unset when the channel is not a ChannelType */
template <typename ChannelType>
static FChannelRestorer MakeDefaultRestorer(const FMovieSceneChannelHandle& InChannelHandle)
{
	if (InChannelHandle.GetChannelTypeName() != ChannelType::StaticStruct()->GetFName())
	{
		return FChannelRestorer();
	}

	const ChannelType* const Channel = InChannelHandle.Cast<ChannelType>().Get();
	if (!Channel)
	{
		return FChannelRestorer();
	}

	// The channel is looked up again on each call, since a redo can run long after this one and a pointer would not last
	return [Default = Channel->GetDefault()](const FMovieSceneChannelHandle& InTargetChannelHandle)
	{
		if (InTargetChannelHandle.GetChannelTypeName() != ChannelType::StaticStruct()->GetFName())
		{
			return;
		}

		ChannelType* const TargetChannel = InTargetChannelHandle.Cast<ChannelType>().Get();
		if (!TargetChannel)
		{
			return;
		}

		if (Default.IsSet())
		{
			TargetChannel->SetDefault(Default.GetValue());
		}
		else
		{
			TargetChannel->RemoveDefault();
		}
	};
}

/**
 * Capture the default value of one of a section's channels. FChannelCurveModel::RemoveKeys writes the channel's
 * current value as its default once its last key is gone, and applying a buffered curve removes every key first, so
 * an apply would otherwise overwrite the default. The returned restorer puts it back, and is unset for a channel
 * type that cannot be buffered. A channel type derived from another is listed by name as well, as the time warp and
 * particle channels are, since a handle carries only the name of its own type.
 */
static FChannelRestorer MakeChannelDefaultRestorer(const FSelectedSectionChannel& InChannel)
{
	using FMakeDefaultRestorer = FChannelRestorer (*)(const FMovieSceneChannelHandle&);

	const FMovieSceneChannelHandle ChannelHandle = FindSectionChannel(InChannel.Section, InChannel.Slot);
	if (!ChannelHandle.Get())
	{
		return FChannelRestorer();
	}

	const FMakeDefaultRestorer Makers[] =
	{
		&MakeDefaultRestorer<FMovieSceneFloatChannel>,
		&MakeDefaultRestorer<FMovieSceneDoubleChannel>,
		&MakeDefaultRestorer<FMovieSceneBoolChannel>,
		&MakeDefaultRestorer<FMovieSceneByteChannel>,
		&MakeDefaultRestorer<FMovieSceneIntegerChannel>,
		&MakeDefaultRestorer<FMovieSceneTimeWarpChannel>,
		&MakeDefaultRestorer<FMovieSceneParticleChannel>,
	};

	for (const FMakeDefaultRestorer Maker : Makers)
	{
		if (const FChannelRestorer RestoreDefault = Maker(ChannelHandle))
		{
			return RestoreDefault;
		}
	}

	return FChannelRestorer();
}

/**
 * A restorer for the arrive tangent and tangent mode of each constant or linear key of a channel that follows a cubic
 * key, unset when the channel is not a ChannelType or has no such key. The tangent shapes the segment coming into a
 * constant key, and the mode decides whether the key keeps its tangents once it is made cubic. The curve change
 * stores such a key's attributes without either.
 */
template <typename ChannelType>
static FChannelRestorer MakeArriveTangentRestorer(const FMovieSceneChannelHandle& InChannelHandle)
{
	if (InChannelHandle.GetChannelTypeName() != ChannelType::StaticStruct()->GetFName())
	{
		return FChannelRestorer();
	}

	const ChannelType* const Channel = InChannelHandle.Cast<ChannelType>().Get();
	if (!Channel)
	{
		return FChannelRestorer();
	}

	// What the curve change does not store of one such key
	struct FArriveTangent
	{
		float Tangent = 0.f;
		ERichCurveTangentMode Mode = RCTM_Auto;
	};

	const TArrayView<const FFrameNumber> Times = Channel->GetTimes();
	const TArrayView<const typename ChannelType::ChannelValueType> Values = Channel->GetValues();
	TMap<FFrameNumber, FArriveTangent> ArriveTangents;
	for (int32 KeyIndex = 1; KeyIndex < Values.Num(); ++KeyIndex)
	{
		const typename ChannelType::ChannelValueType& Value = Values[KeyIndex];
		if (Value.InterpMode != RCIM_Cubic && Values[KeyIndex - 1].InterpMode == RCIM_Cubic)
		{
			ArriveTangents.Add(Times[KeyIndex], FArriveTangent{ Value.Tangent.ArriveTangent, Value.TangentMode.GetValue() });
		}
	}

	if (ArriveTangents.IsEmpty())
	{
		return FChannelRestorer();
	}

	// The keys are found again by time on each call, so nothing here depends on their handles
	return [ArriveTangents = MoveTemp(ArriveTangents)](const FMovieSceneChannelHandle& InTargetChannelHandle)
	{
		if (InTargetChannelHandle.GetChannelTypeName() != ChannelType::StaticStruct()->GetFName())
		{
			return;
		}

		ChannelType* const TargetChannel = InTargetChannelHandle.Cast<ChannelType>().Get();
		if (!TargetChannel)
		{
			return;
		}

		const TArrayView<const FFrameNumber> TargetTimes = TargetChannel->GetTimes();
		const TArrayView<typename ChannelType::ChannelValueType> TargetValues = TargetChannel->GetData().GetValues();
		for (int32 KeyIndex = 0; KeyIndex < TargetValues.Num(); ++KeyIndex)
		{
			const FArriveTangent* const ArriveTangent = ArriveTangents.Find(TargetTimes[KeyIndex]);
			typename ChannelType::ChannelValueType& TargetValue = TargetValues[KeyIndex];
			if (ArriveTangent && TargetValue.InterpMode != RCIM_Cubic)
			{
				TargetValue.Tangent.ArriveTangent = ArriveTangent->Tangent;
				TargetValue.TangentMode = ArriveTangent->Mode;
			}
		}
	};
}

/** A restorer for what a redo loses of a channel's key tangents, unset when it loses none or its type has no tangents */
static FChannelRestorer MakeChannelArriveTangentRestorer(const FMovieSceneChannelHandle& InChannelHandle)
{
	using FMakeArriveTangentRestorer = FChannelRestorer (*)(const FMovieSceneChannelHandle&);

	const FMakeArriveTangentRestorer Makers[] =
	{
		&MakeArriveTangentRestorer<FMovieSceneFloatChannel>,
		&MakeArriveTangentRestorer<FMovieSceneDoubleChannel>,
		&MakeArriveTangentRestorer<FMovieSceneTimeWarpChannel>,
	};

	for (const FMakeArriveTangentRestorer Maker : Makers)
	{
		if (const FChannelRestorer RestoreArriveTangents = Maker(InChannelHandle))
		{
			return RestoreArriveTangents;
		}
	}

	return FChannelRestorer();
}

/**
 * Puts back what a redo of an apply loses on a section channel. Redo loads the section and then runs the curve change
 * again, which removes the applied keys before adding them back. That writes the channel's default value a second time
 * and adds each constant or linear key that follows a cubic key back without its arrive tangent and tangent mode. This
 * record is stored after the curve change, so redo runs it after that change and undo runs it before. The tangents
 * are the ones the apply wrote, since the curve change adds the applied keys back. The default value is read on undo,
 * before the curve change is reverted, since a caller's transaction can change it again after the apply. Undo has
 * nothing of its own to put back, since the records captured before the apply restore the channel.
 */
class FRestoreChannelOnRedoChange final : public FCommandChange
{
public:
	FRestoreChannelOnRedoChange(const FSectionChannelSlot& InChannelSlot, const FChannelRestorer& InRestoreArriveTangents)
		: ChannelSlot(InChannelSlot)
		, RestoreArriveTangents(InRestoreArriveTangents)
	{
	}

	virtual void Apply(UObject* const InObject) override
	{
		if (UMovieSceneSection* const Section = Cast<UMovieSceneSection>(InObject))
		{
			const FMovieSceneChannelHandle ChannelHandle = FindSectionChannel(Section, ChannelSlot);
			if (RestoreDefault)
			{
				RestoreDefault(ChannelHandle);
			}

			if (RestoreArriveTangents)
			{
				RestoreArriveTangents(ChannelHandle);
			}
		}
	}

	virtual void Revert(UObject* const InObject) override
	{
		if (UMovieSceneSection* const Section = Cast<UMovieSceneSection>(InObject))
		{
			RestoreDefault = MakeChannelDefaultRestorer(FSelectedSectionChannel{ Section, ChannelSlot });
		}
	}

	virtual FString ToString() const override
	{
		return TEXT("Restore Channel On Redo");
	}

private:
	const FSectionChannelSlot ChannelSlot;

	// Read from the channel on each undo, and unset before the first
	FChannelRestorer RestoreDefault;

	// Unset for a channel with no constant or linear key after a cubic key
	const FChannelRestorer RestoreArriveTangents;
};

/**
 * Put a section channel's default value back after an apply, and store the record that puts back what a redo of the
 * open transaction would lose
 */
static void RestoreChannelAfterApply(const FSelectedSectionChannel& InChannel, const FChannelRestorer& InRestoreDefault)
{
	UMovieSceneSection* const Section = InChannel.Section;
	const FMovieSceneChannelHandle ChannelHandle = FindSectionChannel(Section, InChannel.Slot);
	InRestoreDefault(ChannelHandle);

	// The apply told the section's listeners about the default it wrote, so they are told again now that it is back
	Section->MarkAsChanged();
	if (GUndo)
	{
		GUndo->StoreUndo(Section, MakeUnique<FRestoreChannelOnRedoChange>(InChannel.Slot, MakeChannelArriveTangentRestorer(ChannelHandle)));
	}
}

/** The Sequencer outliner row behind each Curve Editor tree item */
using FCurveEditorTreeRows = TMap<FCurveEditorTreeItemID, UE::Sequencer::FViewModelPtr>;

/** Gather every Curve Editor tree row in one walk of the outliner, so each selected curve is a lookup and not another walk */
static FCurveEditorTreeRows FindCurveEditorTreeRows(const TSharedPtr<ISequencer>& InSequencer)
{
	using namespace UE::Sequencer;

	FCurveEditorTreeRows TreeRows;
	if (!InSequencer.IsValid())
	{
		return TreeRows;
	}

	const TSharedPtr<FOutlinerViewModel> OutlinerViewModel = InSequencer->GetViewModel()->GetOutliner();
	TParentFirstChildIterator<IOutlinerExtension> OutlinerExtensionIt = OutlinerViewModel->GetRootItem()->GetDescendantsOfType<IOutlinerExtension>();
	for (; OutlinerExtensionIt; ++OutlinerExtensionIt)
	{
		const FViewModelPtr CurrentItem = OutlinerExtensionIt.GetCurrentItem();
		if (const TViewModelPtr<ICurveEditorTreeItemExtension> CurveEditorItem = CurrentItem.ImplicitCast())
		{
			const FCurveEditorTreeItemID TreeItem = CurveEditorItem->GetCurveEditorItemID();
			if (TreeItem != FCurveEditorTreeItemID::Invalid())
			{
				TreeRows.Add(TreeItem, CurrentItem);
			}
		}
	}

	return TreeRows;
}

/**
 * The Sequencer channel a curve edits in a section. The curve's Curve Editor tree row identifies it, which the channel
 * name cannot when two channels of a section share one. The name is the fallback for a curve with no such row.
 */
static FMovieSceneChannelHandle FindCurveChannel(const FCurveEditorTreeRows& InTreeRows, const FCurveEditorTreeItemID InTreeItem, UMovieSceneSection* const InSection, const FName InChannelName)
{
	using namespace UE::Sequencer;

	const FMovieSceneChannelHandle ChannelByName = InSection->GetChannelProxy().GetChannelByName(InChannelName);
	const FViewModelPtr* const TreeRow = InTreeRows.Find(InTreeItem);
	if (!TreeRow)
	{
		return ChannelByName;
	}

	// A channel group row holds the channel itself. A single-channel track, track row or section item makes its curve
	// from its first top-level channel.
	TSharedPtr<IKeyArea> KeyArea;
	if (const TViewModelPtr<FChannelGroupOutlinerModel> ChannelGroup = CastViewModel<FChannelGroupOutlinerModel>(*TreeRow))
	{
		KeyArea = ChannelGroup->GetKeyArea(InSection);
	}
	else if (const TViewModelPtr<ITopLevelChannelHolderExtension> ChannelHolder = TreeRow->ImplicitCast())
	{
		const FViewModelChildren TopLevelChannels = ChannelHolder->GetTopLevelChannels();
		const auto ChannelIt(TopLevelChannels.IterateSubList<FChannelGroupModel>());
		if (ChannelIt)
		{
			KeyArea = ChannelIt->GetKeyArea(InSection);
		}
	}

	if (KeyArea.IsValid())
	{
		// A row channel that has expired or carries another name is not this curve's, so the name decides instead
		const FMovieSceneChannelHandle& RowChannel = KeyArea->GetChannel();
		const FMovieSceneChannelMetaData* const MetaData = RowChannel.GetMetaData();
		if (MetaData && MetaData->Name == InChannelName)
		{
			return RowChannel;
		}
	}

	return ChannelByName;
}

void USequencerCurveEditorObject::ApplyOrSwapBufferedCurves(const TCHAR* const InOperation, const bool bInSwap)
{
	using namespace UE::SequencerScripting;

	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(InOperation, true);
	if (!CurveEditor.IsValid())
	{
		return;
	}

	const TSet<FCurveModelID> Selection = CurveEditor->GetSelectionFromTreeAndKeys();
	if (Selection.IsEmpty())
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("%s requires selected curves"), InOperation));
		return;
	}

	if (CurveEditor->GetNumBufferedCurves() == 0)
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("%s requires buffered curves"), InOperation));
		return;
	}

	const FCurveEditorTreeRows TreeRows = FindCurveEditorTreeRows(CurrentSequencer.Pin());
	TMap<FCurveModelID, FSelectedSectionChannel> SectionChannels;
	TMap<FCurveModelID, FChannelRestorer> DefaultRestorers;
	TMap<FCurveModelID, FString> SelectedCurveNames;
	TSet<UObject*> ObjectsToCapture;
	for (const FCurveModelID& CurveID : Selection)
	{
		const FCurveModel* const TargetCurve = CurveEditor->FindCurve(CurveID);
		if (!TargetCurve)
		{
			RaiseScriptingChannelError(FString::Printf(TEXT("%s found a selected curve that no longer exists"), InOperation));
			return;
		}

		const FString CurveName = TargetCurve->GetLongDisplayName().ToString();

		// FCurveEditor::ApplyBufferedCurveToTarget is generic: it clears every key on the target and re-adds from the
		// buffered curve's FKeyPosition/FKeyAttributes alone, which carry no type-specific payload. A target that
		// doesn't support buffering itself (as Event and Constraint channel curves don't) can still have its keys
		// replaced this way, silently discarding whatever payload those keys carried (e.g. an event channel's
		// triggered events). Raise instead, and before the owner check, since an event channel curve has no owner.
		if (!TargetCurve->CreateBufferedCurveCopy())
		{
			RaiseScriptingChannelError(FString::Printf(TEXT("%s cannot write to '%s', which does not support buffering"), InOperation, *CurveName));
			return;
		}

		UObject* const OwningObject = TargetCurve->GetOwningObjectOrOuter<UMovieSceneSection>();
		UObject* const CurveOwner = TargetCurve->GetOwningObject();
		if (!CheckObjectAccessForScripting(OwningObject ? OwningObject : CurveOwner, true, TEXT("A writable curve owner is required")))
		{
			return;
		}

		// FCurveEditor::ApplyBufferedCurves leaves a read-only curve as it is, which would be reported below as unmatched
		if (TargetCurve->IsReadOnly())
		{
			RaiseScriptingChannelError(FString::Printf(TEXT("%s cannot write to '%s', which is read-only"), InOperation, *CurveName));
			return;
		}

		if (UMovieSceneSection* const OwningSection = Cast<UMovieSceneSection>(OwningObject))
		{
			const FName ChannelName = TargetCurve->GetChannelName();
			const FMovieSceneChannelHandle ChannelHandle = FindCurveChannel(TreeRows, CurveEditor->GetTreeIDFromCurveID(CurveID), OwningSection, ChannelName);
			const FSelectedSectionChannel SectionChannel{ OwningSection, { ChannelHandle.GetChannelTypeName(), ChannelHandle.GetChannelIndex(), ChannelName } };
			SectionChannels.Add(CurveID, SectionChannel);
			if (FChannelRestorer RestoreDefault = MakeChannelDefaultRestorer(SectionChannel))
			{
				DefaultRestorers.Add(CurveID, MoveTemp(RestoreDefault));
			}

			ObjectsToCapture.Add(OwningSection);
		}

		// A curve can keep its keys in an object other than its section, as a time warp curve does. A curve whose model
		// reports no owning section gets no entry above, so its default value and its section's range are left as the
		// apply wrote them. A time warp curve's model reports its section although its owner sits outside it.
		if (CurveOwner)
		{
			ObjectsToCapture.Add(CurveOwner);
		}

		SelectedCurveNames.Add(CurveID, CurveName);
	}

	// Undo reverts the curve change first and then restores each object to the state its first Modify() in the
	// transaction captured (UE-331831). FChannelCurveModel::AddKeys and the growth below can both call Modify() on a
	// section after its keys have been replaced, and growing a section's start does the same to the owner of a relative
	// channel, so capture every section and curve owner here, before anything is applied. Later Modify() calls keep
	// this first capture. Modify(false) so a call that matches nothing does not dirty the package. An object that a
	// caller's transaction already holds a record for is not captured here. When that record is a curve change, undo
	// has only the curve changes to go by. It then leaves the section at the range the apply grew it to, and removing
	// the applied keys overwrites the default value.
	const bool bIsOutermostTransaction = GEditor && !GEditor->IsTransactionActive();
	FScopedTransaction Transaction(bInSwap
		? NSLOCTEXT("CurveEditor", "SwapBufferedCurves", "Swap Buffered Curves")
		: NSLOCTEXT("CurveEditor", "ApplyBufferedCurves", "Apply Buffered Curves"));
	for (UObject* const ObjectToCapture : ObjectsToCapture)
	{
		ObjectToCapture->Modify(false);
	}

	// FBezierChannelCurveModel::GetKeyAttributes reports tangent weights for cubic keys only, so a buffered curve holds
	// none for the arrive tangent of a constant key. That key is applied unweighted, as the Curve Editor's own command
	// applies it. The apply tells each section's listeners about the change while a channel still holds the default
	// that removing its keys wrote. The loop below puts the old default back and tells them again.
	TSet<FCurveModelID> CurvesApplied;
	const bool bMatched = CurveEditor->ApplyBufferedCurves(Selection, bInSwap, &CurvesApplied);

	for (const FCurveModelID& CurveID : CurvesApplied)
	{
		if (const FSelectedSectionChannel* const SectionChannel = SectionChannels.Find(CurveID))
		{
			ExpandSectionToLastKey(*SectionChannel);
			if (const FChannelRestorer* const RestoreDefault = DefaultRestorers.Find(CurveID))
			{
				RestoreChannelAfterApply(*SectionChannel, *RestoreDefault);
			}
		}
	}

	const int32 NumCurvesApplied = CurvesApplied.Num();
	const int32 NumCurvesSelected = Selection.Num();
	if (!bMatched)
	{
		// Nothing was applied, so the transaction is cancelled rather than left to end with no change. Only the outermost
		// one is, since cancelling a transaction nested in a caller's own cancels the caller's as well.
		if (bIsOutermostTransaction)
		{
			Transaction.Cancel();
		}

		RaiseScriptingChannelError(FString::Printf(TEXT("%s could not match the buffered curves to the selected curves"), InOperation));
	}
	else if (NumCurvesApplied != NumCurvesSelected)
	{
		// Sorted so the message does not depend on the order the selection set iterates in
		TArray<FString> UnmatchedCurveNames;
		for (const TPair<FCurveModelID, FString>& SelectedCurveName : SelectedCurveNames)
		{
			if (!CurvesApplied.Contains(SelectedCurveName.Key))
			{
				UnmatchedCurveNames.Add(FString::Printf(TEXT("'%s'"), *SelectedCurveName.Value));
			}
		}

		UnmatchedCurveNames.Sort();
		RaiseScriptingChannelError(FString::Printf(TEXT("%s matched only %d of %d selected curves, leaving %s unmatched")
			, InOperation, NumCurvesApplied, NumCurvesSelected, *FString::Join(UnmatchedCurveNames, TEXT(", "))));
	}
}

int32 USequencerCurveEditorObject::GetNumBufferedCurves() const
{
	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("GetNumBufferedCurves"), false);
	return CurveEditor.IsValid() ? CurveEditor->GetNumBufferedCurves() : 0;
}

void USequencerCurveEditorObject::PinCurve(const FSequencerChannelProxy& Channel, const bool bPin)
{
	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("PinCurve"), true);
	if (!CurveEditor.IsValid())
	{
		return;
	}

	const FCurveEditorTreeItemID TreeItemID = FindCurveEditorTreeItem(Channel);
	FCurveEditorTreeItem* const TreeItem = TreeItemID != FCurveEditorTreeItemID::Invalid() ? CurveEditor->FindTreeItem(TreeItemID) : nullptr;
	if (!TreeItem)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("PinCurve found no Curve Editor tree item for channel '%s'"), *Channel.ChannelName.ToString()));
		return;
	}

	const TArrayView<const FCurveModelID> Curves = TreeItem->GetCurves();
	const auto IsPinned = [&CurveEditor](const FCurveModelID& InCurveID) { return CurveEditor->IsCurvePinned(InCurveID); };
	const bool bAllPinned = !Curves.IsEmpty() && Algo::AllOf(Curves, IsPinned);
	const bool bAnyPinned = Algo::AnyOf(Curves, IsPinned);
	if (bPin ? bAllPinned : !bAnyPinned)
	{
		return;
	}

	// Pins and unpins as SCurveEditorTreePin does.
	if (bPin)
	{
		const TArrayView<const FCurveModelID> CurvesToPin = TreeItem->GetOrCreateCurves(CurveEditor.Get());
		if (CurvesToPin.IsEmpty())
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("PinCurve found no curve to pin for channel '%s'"), *Channel.ChannelName.ToString()));
			return;
		}
		for (const FCurveModelID& CurveID : CurvesToPin)
		{
			CurveEditor->PinCurve(CurveID);
		}
		return;
	}

	if (CurveEditor->GetTreeSelectionState(TreeItemID) == ECurveEditorTreeSelectionState::Explicit)
	{
		for (const FCurveModelID& CurveID : Curves)
		{
			CurveEditor->UnpinCurve(CurveID);
		}
	}
	else
	{
		TreeItem->DestroyCurves(CurveEditor.Get());
	}
	CurveEditor->RemoveFromTreeSelection(MakeArrayView(&TreeItemID, 1));
}

bool USequencerCurveEditorObject::IsCurvePinned(const FSequencerChannelProxy& Channel)
{
	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("IsCurvePinned"), false);
	if (!CurveEditor.IsValid() || !Channel.Section)
	{
		return false;
	}

	const TOptional<FCurveModelID> CurveID = GetCurve(Channel.Section, Channel.ChannelName);
	return CurveID.IsSet() && CurveEditor->IsCurvePinned(CurveID.GetValue());
}

TArray<FSequencerChannelProxy> USequencerCurveEditorObject::GetPinnedChannels() const
{
	TArray<FSequencerChannelProxy> Channels;
	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("GetPinnedChannels"), false);
	if (!CurveEditor.IsValid())
	{
		return Channels;
	}

	for (const FCurveModelID& CurveID : CurveEditor->GetPinnedCurves())
	{
		const FCurveModel* const Curve = CurveEditor->FindCurve(CurveID);
		if (UMovieSceneSection* const Section = Curve ? Curve->GetOwningObjectOrOuter<UMovieSceneSection>() : nullptr)
		{
			Channels.Emplace(Curve->GetChannelName(), Section);
		}
	}
	Channels.Sort([](const FSequencerChannelProxy& A, const FSequencerChannelProxy& B)
	{
		const FString PathA = A.Section->GetPathName();
		const FString PathB = B.Section->GetPathName();
		return PathA != PathB ? PathA < PathB : A.ChannelName.LexicalLess(B.ChannelName);
	});
	return Channels;
}

void USequencerCurveEditorObject::ExpandAllNodes()
{
	if (const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("ExpandAllNodes"), true))
	{
		CurveEditor->ExpandAllNodes();
	}
}

void USequencerCurveEditorObject::CollapseAllNodes()
{
	if (const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("CollapseAllNodes"), true))
	{
		CurveEditor->CollapseAllNodes();
	}
}

void USequencerCurveEditorObject::SortAllNodes()
{
	if (const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorOrRaise(TEXT("SortAllNodes"), true))
	{
		CurveEditor->SortAllNodes();
	}
}

FCurveEditorTreeItemID USequencerCurveEditorObject::FindCurveEditorTreeItem(const FSequencerChannelProxy& InChannel) const
{
	using namespace UE::Sequencer;
	const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
	if (!Sequencer.IsValid() || !InChannel.Section)
	{
		return FCurveEditorTreeItemID::Invalid();
	}

	const auto IsChannel = [&InChannel](const TSharedPtr<FChannelModel>& InChannelModel)
	{
		return InChannelModel.IsValid() && InChannelModel->GetChannelName() == InChannel.ChannelName;
	};

	const TSharedPtr<FOutlinerViewModel> OutlinerViewModel = Sequencer->GetViewModel()->GetOutliner();
	TParentFirstChildIterator<IOutlinerExtension> OutlinerExtenstionIt = OutlinerViewModel->GetRootItem()->GetDescendantsOfType<IOutlinerExtension>();
	for (; OutlinerExtenstionIt; ++OutlinerExtenstionIt)
	{
		bool bHoldsChannel = false;
		if (TViewModelPtr<FChannelGroupOutlinerModel> ChannelModel = CastViewModel<FChannelGroupOutlinerModel>(OutlinerExtenstionIt.GetCurrentItem()))
		{
			bHoldsChannel = IsChannel(ChannelModel->GetChannel(InChannel.Section));
		}
		// Single-channel tracks, track rows and section items make their curves from their first top-level channel.
		else if (TViewModelPtr<ITopLevelChannelHolderExtension> ChannelHolder = OutlinerExtenstionIt.GetCurrentItem().ImplicitCast())
		{
			FViewModelChildren TopLevelChannels = ChannelHolder->GetTopLevelChannels();
			const auto ChannelIt(TopLevelChannels.IterateSubList<FChannelGroupModel>());
			bHoldsChannel = ChannelIt && IsChannel(ChannelIt->GetChannel(InChannel.Section));
		}

		if (bHoldsChannel)
		{
			if (TViewModelPtr<ICurveEditorTreeItemExtension> CurveEditorItem = OutlinerExtenstionIt.GetCurrentItem().ImplicitCast())
			{
				const FCurveEditorTreeItemID CurveEditorTreeItem = CurveEditorItem->GetCurveEditorItemID();
				if (CurveEditorTreeItem != FCurveEditorTreeItemID::Invalid())
				{
					return CurveEditorTreeItem;
				}
			}
		}
	}
	return FCurveEditorTreeItemID::Invalid();
}

void USequencerCurveEditorObject::ShowCurve(const FSequencerChannelProxy& ChannelProxy, bool bShowCurve)
{
	using namespace UE::Sequencer;
	TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditor();
	if (CurrentSequencer.IsValid() && CurveEditor.IsValid())
	{
		if (IsCurveShown(ChannelProxy) != bShowCurve)
		{
			const TSharedPtr<FSequencerEditorViewModel> SequencerViewModel = CurrentSequencer.Pin()->GetViewModel();
			const FCurveEditorExtension* CurveEditorExtension = SequencerViewModel->CastDynamic<FCurveEditorExtension>();
			check(CurveEditorExtension);
			const FCurveEditorTreeItemID CurveEditorTreeItem = FindCurveEditorTreeItem(ChannelProxy);
			if (CurveEditorTreeItem != FCurveEditorTreeItemID::Invalid())
			{
				TSharedPtr<SCurveEditorTree> CurveEditorTreeView = CurveEditorExtension->GetCurveEditorTreeView();
				CurveEditorTreeView->SetItemSelection(CurveEditorTreeItem, bShowCurve);
			}
		}
	}
}

bool USequencerCurveEditorObject::IsCurveShown(const FSequencerChannelProxy& ChannelProxy)
{
	TOptional<FCurveModelID> CurveModelID;
	if (UMovieSceneSection* Section = ChannelProxy.Section)
	{
		CurveModelID = USequencerCurveEditorObject::GetCurve(Section, ChannelProxy.ChannelName);
	}
	return CurveModelID.IsSet();
}

TOptional<FCurveModelID> USequencerCurveEditorObject::GetCurve(UMovieSceneSection* InSection, const FName& InName)
{
	TOptional<FCurveModelID> OptCurveModel;
	TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditor();
	if (CurrentSequencer.IsValid() && CurveEditor.IsValid())
	{
		const TMap<FCurveModelID, TUniquePtr<FCurveModel>>& Curves = CurveEditor->GetCurves();
		for (const TPair <FCurveModelID, TUniquePtr<FCurveModel>>& Pair : Curves)
		{
			if (Pair.Value.IsValid() && Pair.Value->GetOwningObjectOrOuter<UMovieSceneSection>() == InSection && Pair.Value->GetChannelName() == InName)
			{
				OptCurveModel = Pair.Key;
				break;
			}
		}
	}
	return OptCurveModel;
}

void USequencerCurveEditorObject::SelectKeys(const FSequencerChannelProxy& ChannelProxy, const TArray<int32>& Indices)
{
	TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditor();
	if (CurrentSequencer.IsValid() && CurveEditor.IsValid())
	{
		if (UMovieSceneSection* Section = ChannelProxy.Section)
		{
			TOptional<FCurveModelID> CurveModelID = USequencerCurveEditorObject::GetCurve(Section, ChannelProxy.ChannelName);
			if(CurveModelID.IsSet())
			{
				if (FMovieSceneChannel* MovieSceneChannel = UMovieSceneSectionExtensions::GetMovieSceneChannel(Section, ChannelProxy.ChannelName))
				{
					// FMovieSceneChannelData::GetHandle asserts on an index outside the channel's keys, so those are skipped
					const int32 NumKeys = MovieSceneChannel->GetNumKeys();
					TArray<FKeyHandle> Handles;
					for (int32 Index : Indices)
					{
						if (Index < 0 || Index >= NumKeys)
						{
							continue;
						}

						FKeyHandle Handle = MovieSceneChannel->GetHandle(Index);
						if (Handle != FKeyHandle::Invalid())
						{
							Handles.Add(Handle);
						}
					}
					CurveEditor->Selection.Add(CurveModelID.GetValue(), ECurvePointType::Key, Handles);
				}
			}
		}
	}
}

void USequencerCurveEditorObject::SetSequencer(TSharedPtr<ISequencer>& InSequencer)
{
	using namespace UE::Sequencer;
	CurrentSequencer = TWeakPtr<ISequencer>(InSequencer);
}

bool USequencerCurveEditorObject::HasCustomColorForChannel(UClass* Class, const FString& Identifier)
{
	const UCurveEditorSettings* Settings = GetDefault<UCurveEditorSettings>();
	if (Settings)
	{
		TOptional<FLinearColor> OptColor = Settings->GetCustomColor(Class, Identifier);
		return OptColor.IsSet();
	}
	return false;
}

FLinearColor USequencerCurveEditorObject::GetCustomColorForChannel(UClass* Class, const FString& Identifier)
{
	FLinearColor Color(FColor::White);
	const UCurveEditorSettings* Settings = GetDefault<UCurveEditorSettings>();
	if (Settings)
	{
		TOptional<FLinearColor> OptColor = Settings->GetCustomColor(Class, Identifier);
		if (OptColor.IsSet())
		{
			return OptColor.GetValue();
		}
	}
	return Color;
}

void USequencerCurveEditorObject::SetCustomColorForChannel(UClass* Class, const FString& Identifier, const FLinearColor& NewColor)
{
	UCurveEditorSettings* Settings = GetMutableDefault<UCurveEditorSettings>();
	if (Settings)
	{
		Settings->SetCustomColor(Class, Identifier, NewColor);
	}
}

void USequencerCurveEditorObject::SetCustomColorForChannels(UClass* Class, const TArray<FString>& Identifiers, const TArray<FLinearColor>& NewColors)
{
	if (Identifiers.Num() != NewColors.Num())
	{
		return;
	}
	UCurveEditorSettings* Settings = GetMutableDefault<UCurveEditorSettings>();
	if (Settings)
	{
		for (int32 Index = 0; Index < Identifiers.Num(); ++Index)
		{
			const FString& Identifier = Identifiers[Index];
			const FLinearColor& NewColor = NewColors[Index];
			Settings->SetCustomColor(Class, Identifier, NewColor);
		}
	}
}

void USequencerCurveEditorObject::DeleteColorForChannels(UClass* Class, const FString& Identifier)
{
	UCurveEditorSettings* Settings = GetMutableDefault<UCurveEditorSettings>();
	if (Settings)
	{
		Settings->DeleteCustomColor(Class, Identifier);
	}
}

void USequencerCurveEditorObject::SetRandomColorForChannels(UClass* Class, const TArray<FString>& Identifiers)
{
	UCurveEditorSettings* Settings = GetMutableDefault<UCurveEditorSettings>();
	if (Settings)
	{
		for (int32 Index = 0; Index < Identifiers.Num(); ++Index)
		{
			const FString& Identifier = Identifiers[Index];
			FLinearColor NewColor = UCurveEditorSettings::GetNextRandomColor();
			Settings->SetCustomColor(Class, Identifier, NewColor);
		}
	}
}

void USequencerCurveEditorObject::ApplyFilter(UCurveEditorFilterBase* Filter)
{
	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditor();
	if (!Filter || !CurveEditor.IsValid())
	{
		return;
	}

	Filter->InitializeFilter(CurveEditor.ToSharedRef());
	ApplyInitializedFilter(Filter);
}

void USequencerCurveEditorObject::ApplyInitializedFilter(UCurveEditorFilterBase* const InFilter)
{
	using namespace UE::CurveEditor;

	TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditor();

	if (!InFilter || !CurveEditor.IsValid())
	{
		return;
	}

	const TMap<FCurveModelID, FKeyHandleSet>& SelectedKeys = CurveEditor->GetSelection().GetAll();

	// Build working key set: selection if non-empty, else all visible curves. The keys are counted, since a curve can
	// be left in the selection with no keys, as an apply of buffered curves leaves it.
	TMap<FCurveModelID, FKeyHandleSet> AllCurveKeys;
	const TMap<FCurveModelID, FKeyHandleSet>* KeysToOperateOn = &SelectedKeys;
	const int32 SelectionCount = CurveEditor->GetSelection().Count();
	const bool bSelectionEmpty = SelectionCount == 0;
	if (bSelectionEmpty)
	{
		for (const TTuple<FCurveModelID, TUniquePtr<FCurveModel>>& CurvePair : CurveEditor->GetCurves())
		{
			FKeyHandleSet& HandleSet = AllCurveKeys.Add(CurvePair.Key);
			for (const FKeyHandle& Handle : CurvePair.Value->GetAllKeys())
			{
				HandleSet.Add(Handle, ECurvePointType::Key);
			}
		}
		KeysToOperateOn = &AllCurveKeys;
	}

	const FText TransactionText = SelectionCount > 0
		? FText::Format(NSLOCTEXT("CurveEditorFilterApply", "Filter Curves", "Filtered {0}|plural(one=Curve, other=Curves)"), SelectionCount)
		: NSLOCTEXT("CurveEditorFilterApply", "Filter All Visible Curves", "Filtered All Visible Curves");

	const FScopedTransaction Transaction(TransactionText);

	TMap<FCurveModelID, FKeyHandleSet> OutKeysToSelect;
	{
		const FScopedCurveChange KeyChange(FCurvesSnapshotBuilder(CurveEditor, *KeysToOperateOn));
		InFilter->ApplyFilter(CurveEditor.ToSharedRef(), *KeysToOperateOn, OutKeysToSelect);
	}

	if (bSelectionEmpty == false) //only reselect if we had selection
	{
		const FScopedSelectionChange SelectionTransaction(CurveEditor);

		CurveEditor->GetSelection().Clear();
		for (const TTuple<FCurveModelID, FKeyHandleSet>& OutSet : OutKeysToSelect)
		{
			CurveEditor->GetSelection().Add(OutSet.Key, ECurvePointType::Key, OutSet.Value.AsArray());
		}
	}
}





