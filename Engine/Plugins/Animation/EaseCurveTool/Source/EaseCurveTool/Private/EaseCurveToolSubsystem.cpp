// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EaseCurveToolSubsystem.h"
#include "EaseCurveLibrary.h"
#include "EaseCurvePreset.h"
#include "EaseCurveTool.h"
#include "EaseCurveToolExtender.h"
#include "Editor.h"
#include "ISequencer.h"
#include "Misc/FrameRate.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "SequencerScriptingAccess.h"

namespace UE::EaseCurveTool::Private
{

/** The tool of the one open Sequencer focused on InSequence, or null after raising */
static TSharedPtr<FEaseCurveTool> FindScriptableTool(UMovieSceneSequence* const InSequence, const bool bInRequireWritable)
{
	using namespace UE::SequencerScripting;

	if (!CheckObjectAccessForScripting(InSequence, bInRequireWritable, TEXT("Sequence is None")))
	{
		return nullptr;
	}

	const TArray<TSharedPtr<FEaseCurveTool>> Tools = FEaseCurveToolExtender::FindToolInstancesBySequence(*InSequence);
	if (Tools.IsEmpty())
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("No open Sequencer is focused on %s"), *InSequence->GetPathName()));
		return nullptr;
	}

	if (Tools.Num() > 1)
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("%d open Sequencers are focused on %s, so its selected keys are ambiguous. Focus it in one of them"), Tools.Num(), *InSequence->GetPathName()));
		return nullptr;
	}

	const TSharedPtr<FEaseCurveTool>& Tool = Tools[0];

	// The Curve Editor refuses edits in a Sequencer opened read-only, so a write through the tool does the same
	const TSharedPtr<ISequencer> Sequencer = Tool->GetSequencer();
	if (bInRequireWritable && Sequencer.IsValid() && Sequencer->IsReadOnly())
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("%s is read-only in the Sequencer focused on it"), *InSequence->GetPathName()));
		return nullptr;
	}

	// The scaling converts between the two rates and asserts on a zero numerator, so a bad rate is refused here instead
	const FFrameRate DisplayRate = Tool->GetDisplayRate();
	const FFrameRate TickResolution = Tool->GetTickResolution();
	if (DisplayRate.Numerator <= 0
		|| DisplayRate.Denominator <= 0
		|| TickResolution.Numerator <= 0
		|| TickResolution.Denominator <= 0)
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("The display rate and tick resolution of %s must be positive"), *InSequence->GetPathName()));
		return nullptr;
	}

	return Tool;
}

/**
 * Checks every section holding a selected key as the Sequencer scripting helpers check a channel's section: its asset must be
 * visible and, when bInRequireWritable is set, writable, not locked and not in a read-only movie scene.
 * @return True when every section passes, otherwise false after raising for the first that does not
 */
static bool CheckSelectionAccess(const FEaseCurveKeySelection& InSelection, const bool bInRequireWritable)
{
	using namespace UE::SequencerScripting;

	for (UMovieSceneSection* const Section : InSelection.GetSections())
	{
		FString Error;
		if (!IsObjectAccessibleForScripting(Section, bInRequireWritable, Error))
		{
			RaiseScriptingChannelError(FString::Printf(TEXT("%s: %s"), *Section->GetPathName(), *Error));
			return false;
		}
	}

	return true;
}

/**
 * @return True when the selection read is the one the Sequencer shows: every selected key was read, every selected key's channel
 * and section are still in the sequence, and every selected float or double key is still in its channel, otherwise false after
 * raising
 */
static bool CheckSelectionCurrent(const FEaseCurveKeySelection& InSelection, const UMovieSceneSequence& InSequence)
{
	using namespace UE::SequencerScripting;

	if (InSelection.HasUnresolvedKeys())
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("A selected key in %s could not be read as a channel key, so the keys to ease are not the ones selected. Select the keys again"), *InSequence.GetPathName()));
		return false;
	}

	if (!InSelection.AreAllKeysLive())
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("A selected float or double key in %s no longer exists, or a selected key's section or channel is no longer in the sequence. Select the keys again"), *InSequence.GetPathName()));
		return false;
	}

	return true;
}

/** Raises the error for a selection in InSequence that an ease would leave unchanged */
static void RaiseNoKeyToEase(const UMovieSceneSequence& InSequence)
{
	using namespace UE::SequencerScripting;

	RaiseScriptingChannelError(FString::Printf(TEXT("No selected float or double key in %s has a key after it to ease to"), *InSequence.GetPathName()));
}

} // namespace UE::EaseCurveTool::Private

bool UEaseCurveToolSubsystem::UsesInstanceDispatch() const
{
	return true;
}

UObject* UEaseCurveToolSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UEaseCurveToolSubsystem>() : nullptr;
}

void UEaseCurveToolSubsystem::ApplyTangentsToSelectedKeys(UMovieSceneSequence* const Sequence
	, const FEaseCurveTangents& Tangents
	, const EEaseCurveToolOperation Operation)
{
	using namespace UE::EaseCurveTool;
	using namespace UE::SequencerScripting;

	if (!Tangents.IsFinite())
	{
		RaiseScriptingChannelError(TEXT("Every tangent and weight must be finite and within the range of a float"));
		return;
	}

	// A negative weight flips the handle through the scaling and comes out as a different tangent
	if (Tangents.StartWeight < 0.0 || Tangents.EndWeight < 0.0)
	{
		RaiseScriptingChannelError(TEXT("Weights must not be negative"));
		return;
	}

	const TSharedPtr<FEaseCurveTool> Tool = Private::FindScriptableTool(Sequence, /*bInRequireWritable=*/true);
	if (!Tool.IsValid())
	{
		return;
	}

	// Read once here, checked, and then handed to the apply, so the keys written are the keys checked
	FEaseCurveKeySelection Selection = Tool->ReadKeySelection();
	if (!Private::CheckSelectionCurrent(Selection, *Sequence) || !Private::CheckSelectionAccess(Selection, /*bInRequireWritable=*/true))
	{
		return;
	}

	// A segment the channel plays without tangents would take the next key's write and change nothing the ease in meant to
	if (Operation == EEaseCurveToolOperation::In && Selection.HasSegmentWithoutTangents())
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("A selected key in %s starts a segment that ignores tangents, so an ease in cannot shape it. Apply InOut, which makes the key cubic"), *Sequence->GetPathName()));
		return;
	}

	if (!Selection.CanSetTangents(Tangents, Operation, Tool->GetDisplayRate(), Tool->GetTickResolution(), Tool->GetAutoFlipTangents()))
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("Scaled to the selected keys in %s, the tangents exceed what a key tangent holds"), *Sequence->GetPathName()));
		return;
	}

	if (!Tool->ApplyTangentsToKeySelection(Selection, Tangents, Operation))
	{
		Private::RaiseNoKeyToEase(*Sequence);
	}
}

void UEaseCurveToolSubsystem::ApplyPresetToSelectedKeys(UMovieSceneSequence* const Sequence
	, UEaseCurveLibrary* const Library
	, const FText& Category
	, const FText& Name
	, const EEaseCurveToolOperation Operation)
{
	using namespace UE::SequencerScripting;

	if (!CheckObjectAccessForScripting(Library, /*bRequireWritable=*/false, TEXT("Library is None")))
	{
		return;
	}

	// Checked here because the preset handle refuses an empty part with an ensure
	if (Category.IsEmpty() || Name.IsEmpty())
	{
		RaiseScriptingChannelError(TEXT("Category and Name must not be empty"));
		return;
	}

	FEaseCurvePreset Preset;
	if (!Library->FindPreset(FEaseCurvePresetHandle(Category, Name), Preset))
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("%s has no preset %s in category %s"), *Library->GetPathName(), *Name.ToString(), *Category.ToString()));
		return;
	}

	ApplyTangentsToSelectedKeys(Sequence, Preset.Tangents, Operation);
}

FEaseCurveTangents UEaseCurveToolSubsystem::GetSelectedKeyTangents(UMovieSceneSequence* const Sequence) const
{
	using namespace UE::EaseCurveTool;

	const TSharedPtr<FEaseCurveTool> Tool = Private::FindScriptableTool(Sequence, /*bInRequireWritable=*/false);
	if (!Tool.IsValid())
	{
		return FEaseCurveTangents();
	}

	FEaseCurveKeySelection Selection = Tool->ReadKeySelection();
	if (!Private::CheckSelectionCurrent(Selection, *Sequence) || !Private::CheckSelectionAccess(Selection, /*bInRequireWritable=*/false))
	{
		return FEaseCurveTangents();
	}

	if (!Selection.CanEase())
	{
		Private::RaiseNoKeyToEase(*Sequence);
		return FEaseCurveTangents();
	}

	return Selection.AverageTangents(Tool->GetDisplayRate(), Tool->GetTickResolution(), Tool->GetAutoFlipTangents());
}

EEaseCurveToolError UEaseCurveToolSubsystem::GetSelectedKeyError(UMovieSceneSequence* const Sequence) const
{
	using namespace UE::EaseCurveTool;
	using namespace UE::SequencerScripting;

	const TSharedPtr<FEaseCurveTool> Tool = Private::FindScriptableTool(Sequence, /*bInRequireWritable=*/false);
	if (!Tool.IsValid())
	{
		return EEaseCurveToolError::None;
	}

	const FEaseCurveKeySelection Selection = Tool->ReadKeySelection();
	if (!Private::CheckSelectionCurrent(Selection, *Sequence) || !Private::CheckSelectionAccess(Selection, /*bInRequireWritable=*/false))
	{
		return EEaseCurveToolError::None;
	}

	if (!Selection.HasCachedKeysToEase())
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("No key is selected in %s"), *Sequence->GetPathName()));
		return EEaseCurveToolError::None;
	}

	// The error flags only describe float and double keys, so None would misreport a selection made of other channels
	if (!Selection.HasFloatOrDoubleKeys())
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("No selected key in %s is on a float or double channel"), *Sequence->GetPathName()));
		return EEaseCurveToolError::None;
	}

	return Selection.GetSelectionError();
}
