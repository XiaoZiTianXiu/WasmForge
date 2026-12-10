// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EaseCurveToolSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Channels/MovieSceneEvent.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Containers/Set.h"
#include "EaseCurve.h"
#include "EaseCurveLibrary.h"
#include "EaseCurvePreset.h"
#include "EaseCurveTangents.h"
#include "EaseCurveTool.h"
#include "EaseCurveToolExtender.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "HAL/IConsoleManager.h"
#include "HAL/UnrealMemory.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "LevelSequence.h"
#include "Math/Range.h"
#include "Misc/Attribute.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModelPtr.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Sections/MovieSceneEventTriggerSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Tracks/MovieSceneEventTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include <limits>

namespace UE::EaseCurveTool::Tests
{

/**
 * One reflected call to a UFUNCTION, made through ProcessEvent so it runs inside a script frame the way Python and tool
 * dispatch run it. Script errors raised during the call are captured instead of being reported to other listeners.
 */
class FEaseCurveToolScriptCall
{
public:
	FEaseCurveToolScriptCall(UObject* const InTarget, const FName InFunctionName)
		: Target(InTarget)
		, Function(InTarget->FindFunctionChecked(InFunctionName))
	{
		Params = static_cast<uint8*>(FMemory::Malloc(FMath::Max<int32>(Function->GetStructureSize(), 1), Function->GetMinAlignment()));
		Function->InitializeStruct(Params);
	}

	~FEaseCurveToolScriptCall()
	{
		Function->DestroyStruct(Params);
		FMemory::Free(Params);
	}

	FEaseCurveToolScriptCall(const FEaseCurveToolScriptCall&) = delete;
	FEaseCurveToolScriptCall& operator=(const FEaseCurveToolScriptCall&) = delete;

	/** The storage of the named parameter or of ReturnValue, whose C++ type ValueType must match */
	template <typename ValueType>
	ValueType& Param(const FName InName)
	{
		FProperty* const Property = Function->FindPropertyByName(InName);
		check(Property);
		return *Property->ContainerPtrToValuePtr<ValueType>(Params);
	}

	/** Invokes the function and returns the script errors it raised, one per line */
	FString CallAndCaptureErrors()
	{
		FString Errors;
		FScopedClaimScriptException Claim;
		const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
			[&Errors](const UObject* InActiveObject, const FFrame& InStackFrame, const FBlueprintExceptionInfo& InInfo)
			{
				if (!Errors.IsEmpty())
				{
					Errors += TEXT("\n");
				}

				Errors += InInfo.GetDescription().ToString();
			});
		Target->ProcessEvent(Function, Params);
		FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
		return Errors;
	}

private:
	UObject* const Target;
	UFunction* const Function;
	uint8* Params = nullptr;
};

/** The init params of a Sequencer hosting InSequence with no toolkit, read-only when asked, as the fixture and the ambiguity test build them */
static FSequencerInitParams MakeTestSequencerInitParams(ULevelSequence* const InSequence, const bool bInReadOnly = false)
{
	FSequencerInitParams InitParams;
	InitParams.RootSequence = InSequence;
	InitParams.ViewParams.UniqueName = TEXT("EaseCurveToolTestSequencer");
	InitParams.ViewParams.bReadOnly = bInReadOnly;
	InitParams.HostCapabilities.bSupportsCurveEditor = true;
	InitParams.PlaybackContext = TAttribute<UObject*>(GEditor->GetEditorWorldContext().World());
	return InitParams;
}

/**
 * A transient level sequence with one float track holding three cubic keys a second and ten units apart and one event track holding a key
 * no ease can set, hosted in a Sequencer with no toolkit, read-only when asked, for as long as the fixture lives
 */
struct FEaseCurveToolTestSequencer
{
	explicit FEaseCurveToolTestSequencer(const bool bInReadOnly = false)
	{
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional));
		Sequence->Initialize();

		UMovieScene* const MovieScene = Sequence->GetMovieScene();
		const FFrameRate TickResolution = MovieScene->GetTickResolution();
		MovieScene->SetPlaybackRange(TRange<FFrameNumber>(FFrameNumber(0), TickResolution.AsFrameNumber(3.0)));

		UMovieSceneFloatTrack* const FloatTrack = MovieScene->AddTrack<UMovieSceneFloatTrack>();
		Section.Reset(Cast<UMovieSceneFloatSection>(FloatTrack->CreateNewSection()));
		Section->SetRange(TRange<FFrameNumber>::All());
		FloatTrack->AddSection(*Section);

		FMovieSceneFloatChannel& Channel = Section->GetChannel();
		Channel.AddCubicKey(FFrameNumber(0), 0.f);
		Channel.AddCubicKey(TickResolution.AsFrameNumber(1.0), 10.f);
		Channel.AddCubicKey(TickResolution.AsFrameNumber(2.0), 20.f);

		UMovieSceneEventTrack* const EventTrack = MovieScene->AddTrack<UMovieSceneEventTrack>();
		EventSection.Reset(Cast<UMovieSceneEventTriggerSection>(EventTrack->CreateNewSection()));
		EventSection->SetRange(TRange<FFrameNumber>::All());
		EventTrack->AddSection(*EventSection);
		EventSection->EventChannel.GetData().AddKey(FFrameNumber(0), FMovieSceneEvent());

		ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer"));
		Sequencer = SequencerModule.CreateSequencer(MakeTestSequencerInitParams(Sequence.Get(), bInReadOnly));
		Sequencer->RefreshTree();
	}

	~FEaseCurveToolTestSequencer()
	{
		Sequencer->Close();
	}

	/** Selects the float key at InIndex in the Sequencer, as a click in its track area does, and returns whether its channel row was found */
	bool SelectKey(const int32 InIndex) const
	{
		using namespace UE::Sequencer;

		const TViewModelPtr<FChannelModel> ChannelModel = FindChannelModel(Section.Get());
		if (!ChannelModel.IsValid())
		{
			return false;
		}

		const FKeyHandle Key = Section->GetChannel().GetData().GetHandle(InIndex);
		Sequencer->GetViewModel()->GetSelection()->KeySelection.Select(ChannelModel, Key);

		return true;
	}

	/** Selects the event key in the Sequencer, which sits on a channel no ease can set, and returns whether its channel row was found */
	bool SelectEventKey() const
	{
		using namespace UE::Sequencer;

		const TViewModelPtr<FChannelModel> ChannelModel = FindChannelModel(EventSection.Get());
		if (!ChannelModel.IsValid())
		{
			return false;
		}

		const FKeyHandle Key = EventSection->EventChannel.GetData().GetHandle(0);
		Sequencer->GetViewModel()->GetSelection()->KeySelection.Select(ChannelModel, Key);

		return true;
	}

	/** Sets the float key at InIndex to InInterpMode with automatic tangents */
	void SetKeyInterpMode(const int32 InIndex, const ERichCurveInterpMode InInterpMode) const
	{
		FMovieSceneFloatValue& Key = Section->GetChannel().GetData().GetValues()[InIndex];
		Key.InterpMode = InInterpMode;
		Key.TangentMode = ERichCurveTangentMode::RCTM_Auto;
	}

	/** Deselects every key in the Sequencer */
	void EmptyKeySelection() const
	{
		Sequencer->GetViewModel()->GetSelection()->KeySelection.Empty();
	}

	/** The Sequencer's row for InSection's channel, or null while its tree has none */
	UE::Sequencer::TViewModelPtr<UE::Sequencer::FChannelModel> FindChannelModel(const UMovieSceneSection* const InSection) const
	{
		using namespace UE::Sequencer;

		for (const TViewModelPtr<FChannelModel>& ChannelModel : Sequencer->GetViewModel()->GetRootModel()->GetDescendantsOfType<FChannelModel>())
		{
			if (ChannelModel->GetSection() == InSection)
			{
				return ChannelModel;
			}
		}

		return TViewModelPtr<FChannelModel>();
	}

	/** The key at InIndex as it is stored now */
	FMovieSceneFloatValue GetKey(const int32 InIndex) const
	{
		return Section->GetChannel().GetValues()[InIndex];
	}

	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<UMovieSceneFloatSection> Section;
	TStrongObjectPtr<UMovieSceneEventTriggerSection> EventSection;
	TSharedPtr<ISequencer> Sequencer;
};

/** An asymmetric ease, a shallow start and a flat end, so a write that swaps the two sides is caught */
static FEaseCurveTangents MakeTestTangents()
{
	return FEaseCurveTangents::MakeFromCubicBezier({ 0.25, 0.1, 0.25, 1.0 });
}

/** A second ease whose end side differs from MakeTestTangents, so an ease in that writes nothing is caught */
static FEaseCurveTangents MakeTestEaseInTangents()
{
	return FEaseCurveTangents::MakeFromCubicBezier({ 0.5, 0.0, 0.5, 0.5 });
}

/** @return True when InKey leaves on the broken, weighted, cubic tangent an ease writes */
static bool LeavesOnEaseTangent(const FMovieSceneFloatValue& InKey)
{
	return InKey.InterpMode == RCIM_Cubic
		&& InKey.TangentMode == RCTM_Break
		&& InKey.Tangent.TangentWeightMode == RCTWM_WeightedBoth
		&& InKey.Tangent.LeaveTangentWeight > 0.f;
}

/** @return True when InKey arrives on the broken, weighted, cubic tangent an ease writes */
static bool ArrivesOnEaseTangent(const FMovieSceneFloatValue& InKey)
{
	return InKey.InterpMode == RCIM_Cubic
		&& InKey.TangentMode == RCTM_Break
		&& InKey.Tangent.TangentWeightMode == RCTWM_WeightedBoth
		&& InKey.Tangent.ArriveTangentWeight > 0.f;
}

/** Routes the transactions a test makes into a buffer of its own, so the editor's undo and redo history is left as it was. A
 * transaction already open keeps the editor's buffer, which the swap would cut off. */
struct FEaseCurveToolTestTransactor
{
	FEaseCurveToolTestTransactor()
		: OriginalBuffer(GEditor->Trans.Get())
		, TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()))
		, BufferGuard(GEditor->Trans, GEditor->IsTransactionActive() ? GEditor->Trans.Get() : TestBuffer.Get())
	{
		TestBuffer->Initialize(1024 * 1024);
	}

	// Keeps the original undo buffer referenced while the guard swaps it out
	const TStrongObjectPtr<UTransactor> OriginalBuffer;
	const TStrongObjectPtr<UTransBuffer> TestBuffer;
	TGuardValue<TObjectPtr<UTransactor>> BufferGuard;
};

} // namespace UE::EaseCurveTool::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEaseCurveToolSubsystemApplyTangentsTest,
	"Sequencer.EaseCurveTool.Subsystem.ApplyTangents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEaseCurveToolSubsystemApplyTangentsTest::RunTest(const FString& Parameters)
{
	using namespace UE::EaseCurveTool::Tests;

	// FFrame::KismetExecutionMessage also logs the (empty) script call stack when called from native code.
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, -1);

	const FEaseCurveToolTestTransactor Transactor;
	const FEaseCurveToolTestSequencer Fixture;

	UEaseCurveToolSubsystem* const Subsystem = GEditor->GetEditorSubsystem<UEaseCurveToolSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestTrue(TEXT("The first key is selected"), Fixture.SelectKey(0)))
	{
		return false;
	}

	const FEaseCurveTangents Tangents = MakeTestTangents();
	const float NextLeaveTangent = Fixture.GetKey(1).Tangent.LeaveTangent;
	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = Tangents;
		TestEqual(TEXT("An ease in out apply raises nothing"), Call.CallAndCaptureErrors(), FString());
	}

	const FMovieSceneFloatValue NextKey = Fixture.GetKey(1);
	TestTrue(TEXT("The selected key leaves on the ease"), LeavesOnEaseTangent(Fixture.GetKey(0)));
	TestTrue(TEXT("The next key arrives on the ease"), ArrivesOnEaseTangent(NextKey));
	TestEqual(TEXT("The next key keeps its leave tangent"), NextKey.Tangent.LeaveTangent, NextLeaveTangent);
	TestEqual(TEXT("The next key still leaves on its auto tangent"), NextKey.Tangent.LeaveTangentWeight, 0.f);
	TestEqual(TEXT("The key after the next is untouched"), static_cast<int32>(Fixture.GetKey(2).TangentMode), static_cast<int32>(RCTM_Auto));

	// Reading back goes through the tool's normalization, so the stored ease matches what was applied
	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyTangents));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestEqual(TEXT("Reading the ease raises nothing"), Call.CallAndCaptureErrors(), FString());
		TestTrue(TEXT("The read ease matches the applied one"), Call.Param<FEaseCurveTangents>(TEXT("ReturnValue")).IsNearlyEqual(Tangents, 0.01));
	}

	const TSharedPtr<UE::EaseCurveTool::FEaseCurveTool> Tool = UE::EaseCurveTool::FEaseCurveToolExtender::FindToolInstance(Fixture.Sequencer.ToSharedRef());
	if (!TestTrue(TEXT("The Sequencer has a tool"), Tool.IsValid()))
	{
		return false;
	}

	TestTrue(TEXT("The graph shows the applied ease"), Tool->GetEaseCurveTangents().IsNearlyEqual(Tangents, 0.01));

	// Out writes only the selected key's leave tangent
	Fixture.EmptyKeySelection();
	if (!TestTrue(TEXT("The second key is selected"), Fixture.SelectKey(1)))
	{
		return false;
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = Tangents;
		Call.Param<EEaseCurveToolOperation>(TEXT("Operation")) = EEaseCurveToolOperation::Out;
		TestEqual(TEXT("An ease out apply raises nothing"), Call.CallAndCaptureErrors(), FString());
	}

	TestTrue(TEXT("The selected key leaves on the ease"), LeavesOnEaseTangent(Fixture.GetKey(1)));
	TestEqual(TEXT("The key after it is untouched by an ease out"), static_cast<int32>(Fixture.GetKey(2).TangentMode), static_cast<int32>(RCTM_Auto));

	// The graph shows the side the ease out wrote and the next key's own arrive side, not the unapplied half of Tangents
	const FEaseCurveTangents GraphTangents = Tool->GetEaseCurveTangents();
	TestTrue(TEXT("The graph start matches the ease out"), FMath::IsNearlyEqual(GraphTangents.Start, Tangents.Start, 0.01) && FMath::IsNearlyEqual(GraphTangents.StartWeight, Tangents.StartWeight, 0.01));
	TestFalse(TEXT("The graph end is not the unapplied half"), FMath::IsNearlyEqual(GraphTangents.EndWeight, Tangents.EndWeight, 0.01));

	// An ease in leaves a linear selected key linear, since the channel evaluates it as cubic against the cubic key after it,
	// and makes the next key cubic even when it was linear, since the auto tangents would otherwise rewrite its arrive side.
	// The channel plays it that way only while Sequencer.LinearCubicInterpolation is on, so the apply is refused while it is
	// off and the keys are checked only while it is on. The variable is read rather than set, so the test leaves it as found.
	const IConsoleVariable* const LinearCubicInterpolation = IConsoleManager::Get().FindConsoleVariable(TEXT("Sequencer.LinearCubicInterpolation"));
	const bool bLinearThenCubicIsCubic = !LinearCubicInterpolation || LinearCubicInterpolation->GetInt() != 0;
	const FEaseCurveTangents EaseInTangents = MakeTestEaseInTangents();
	Fixture.EmptyKeySelection();
	Fixture.SetKeyInterpMode(0, ERichCurveInterpMode::RCIM_Linear);
	Fixture.SetKeyInterpMode(1, ERichCurveInterpMode::RCIM_Linear);
	if (!TestTrue(TEXT("The first key is selected again"), Fixture.SelectKey(0)))
	{
		return false;
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = EaseInTangents;
		Call.Param<EEaseCurveToolOperation>(TEXT("Operation")) = EEaseCurveToolOperation::In;
		const FString Errors = Call.CallAndCaptureErrors();
		if (bLinearThenCubicIsCubic)
		{
			TestEqual(TEXT("An ease in apply raises nothing"), Errors, FString());
		}
		else
		{
			TestTrue(TEXT("An ease in on a linear key is refused while the setting is off"), Errors.Contains(TEXT("ignores tangents")));
		}
	}

	if (bLinearThenCubicIsCubic)
	{
		TestEqual(TEXT("The linear selected key stays linear after an ease in"), static_cast<int32>(Fixture.GetKey(0).InterpMode), static_cast<int32>(RCIM_Linear));
		TestTrue(TEXT("The next key arrives on the ease in as a cubic key"), ArrivesOnEaseTangent(Fixture.GetKey(1)));

		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyTangents));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestEqual(TEXT("Reading the ease in raises nothing"), Call.CallAndCaptureErrors(), FString());
		const FEaseCurveTangents EaseIn = Call.Param<FEaseCurveTangents>(TEXT("ReturnValue"));
		TestTrue(TEXT("The next key arrives on the requested end tangent"), FMath::IsNearlyEqual(EaseIn.End, EaseInTangents.End, 0.01) && FMath::IsNearlyEqual(EaseIn.EndWeight, EaseInTangents.EndWeight, 0.01));
	}

	// A write from the tool itself redraws the interpolation the keys play, since no data change reaches the refresh: an ease in
	// on a linear key before a linear one turns the line cubic while the setting is on and leaves it while it is off
	const FKeyHandle GraphStartKey = Tool->GetToolCurve()->GetStartKeyHandle();
	Fixture.SetKeyInterpMode(0, ERichCurveInterpMode::RCIM_Linear);
	Fixture.SetKeyInterpMode(1, ERichCurveInterpMode::RCIM_Linear);
	Tool->UpdateEaseCurveFromKeySelections();
	TestEqual(TEXT("A linear selected key before a linear key draws as a line"), static_cast<int32>(Tool->GetToolCurve()->FloatCurve.GetKeyInterpMode(GraphStartKey)), static_cast<int32>(RCIM_Linear));
	Tool->SetEaseCurveTangents(Tangents, EEaseCurveToolOperation::In, /*bInBroadcastUpdate=*/true, /*bInSetSequencerTangents=*/true);
	TestEqual(TEXT("An ease in from the tool draws what the keys now play"), static_cast<int32>(Tool->GetToolCurve()->FloatCurve.GetKeyInterpMode(GraphStartKey)), static_cast<int32>(bLinearThenCubicIsCubic ? RCIM_Cubic : RCIM_Linear));

	// The graph draws the step a constant key plays rather than an ease it ignores, and the ease again once the key is cubic
	Fixture.SetKeyInterpMode(0, ERichCurveInterpMode::RCIM_Constant);
	Tool->UpdateEaseCurveFromKeySelections();
	TestEqual(TEXT("A constant selected key draws as a step"), static_cast<int32>(Tool->GetToolCurve()->FloatCurve.GetKeyInterpMode(GraphStartKey)), static_cast<int32>(RCIM_Constant));

	// The step keeps the keys' ease on the graph, so an edit that starts from the graph starts from the keys
	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyTangents));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestEqual(TEXT("Reading the ease behind the step raises nothing"), Call.CallAndCaptureErrors(), FString());
		TestTrue(TEXT("The graph behind the step holds the keys' ease"), Tool->GetEaseCurveTangents().IsNearlyEqual(Call.Param<FEaseCurveTangents>(TEXT("ReturnValue")), 0.01));
	}

	Fixture.SetKeyInterpMode(0, ERichCurveInterpMode::RCIM_Cubic);
	Tool->UpdateEaseCurveFromKeySelections();
	TestEqual(TEXT("A cubic selected key draws as an ease"), static_cast<int32>(Tool->GetToolCurve()->FloatCurve.GetKeyInterpMode(GraphStartKey)), static_cast<int32>(RCIM_Cubic));

	// Nothing selected draws the default ease, not the mode of the keys selected before
	Fixture.SetKeyInterpMode(0, ERichCurveInterpMode::RCIM_Constant);
	Tool->UpdateEaseCurveFromKeySelections();
	Fixture.EmptyKeySelection();
	Tool->UpdateEaseCurveFromKeySelections();
	TestEqual(TEXT("An empty selection draws the default ease"), static_cast<int32>(Tool->GetToolCurve()->FloatCurve.GetKeyInterpMode(GraphStartKey)), static_cast<int32>(RCIM_Cubic));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEaseCurveToolSubsystemApplyPresetTest,
	"Sequencer.EaseCurveTool.Subsystem.ApplyPreset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEaseCurveToolSubsystemApplyPresetTest::RunTest(const FString& Parameters)
{
	using namespace UE::EaseCurveTool::Tests;

	// FFrame::KismetExecutionMessage also logs the (empty) script call stack when called from native code.
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, -1);

	const FEaseCurveToolTestTransactor Transactor;
	const FEaseCurveToolTestSequencer Fixture;

	UEaseCurveToolSubsystem* const Subsystem = GEditor->GetEditorSubsystem<UEaseCurveToolSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestTrue(TEXT("The first key is selected"), Fixture.SelectKey(0)))
	{
		return false;
	}

	const FText Category = FText::FromString(TEXT("Test"));
	const FText Name = FText::FromString(TEXT("Cubic"));
	const TStrongObjectPtr<UEaseCurveLibrary> Library(NewObject<UEaseCurveLibrary>(GetTransientPackage(), NAME_None, RF_Transient));
	Library->AddPreset(FEaseCurvePreset(Category, Name, MakeTestTangents()));

	// The property system and Python compare presets field by field, so other tangents or another case of the name is a change,
	// while the library still finds a preset by name without regard to case
	{
		const FEaseCurvePreset Preset(Category, Name, MakeTestTangents());
		const FEaseCurvePreset SamePreset(Category, Name, MakeTestTangents());
		const FEaseCurvePreset OtherTangents(Category, Name, FEaseCurveTangents(0.0, 0.5, 0.0, 0.5));
		const FEaseCurvePreset OtherCase(Category, FText::FromString(TEXT("cubic")), MakeTestTangents());
		const UScriptStruct* const PresetStruct = FEaseCurvePreset::StaticStruct();
		TestTrue(TEXT("An equal preset compares identical"), PresetStruct->CompareScriptStruct(&Preset, &SamePreset, PPF_None));
		TestFalse(TEXT("A preset with other tangents does not compare identical"), PresetStruct->CompareScriptStruct(&Preset, &OtherTangents, PPF_None));
		TestFalse(TEXT("A preset whose name differs in case does not compare identical"), PresetStruct->CompareScriptStruct(&Preset, &OtherCase, PPF_None));
		TestTrue(TEXT("The library lookup still matches the name without regard to case"), Preset == OtherCase);
	}

	// A write to the presets property, from the details panel or a script, tells the widgets as the library's own mutators do
	{
		bool bChanged = false;
		const FDelegateHandle Handle = Library->OnPresetChanged().AddLambda([&bChanged]()
			{
				bChanged = true;
			});
		FPropertyChangedEvent PresetsChanged(UEaseCurveLibrary::StaticClass()->FindPropertyByName(TEXT("Presets")));
		Library->PostEditChangeProperty(PresetsChanged);
		Library->OnPresetChanged().Remove(Handle);
		TestTrue(TEXT("A property write broadcasts the preset change"), bChanged);
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyPresetToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<UEaseCurveLibrary*>(TEXT("Library")) = Library.Get();
		Call.Param<FText>(TEXT("Category")) = Category;
		Call.Param<FText>(TEXT("Name")) = FText::FromString(TEXT("cubic"));
		TestEqual(TEXT("A preset found without regard to case raises nothing"), Call.CallAndCaptureErrors(), FString());
	}

	TestTrue(TEXT("The selected key leaves on the preset's ease"), LeavesOnEaseTangent(Fixture.GetKey(0)));
	TestTrue(TEXT("The next key arrives on the preset's ease"), ArrivesOnEaseTangent(Fixture.GetKey(1)));

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyTangents));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestEqual(TEXT("Reading the preset ease raises nothing"), Call.CallAndCaptureErrors(), FString());
		TestTrue(TEXT("The keys carry the preset's tangents"), Call.Param<FEaseCurveTangents>(TEXT("ReturnValue")).IsNearlyEqual(MakeTestTangents(), 0.01));
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyPresetToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<UEaseCurveLibrary*>(TEXT("Library")) = Library.Get();
		Call.Param<FText>(TEXT("Category")) = Category;
		Call.Param<FText>(TEXT("Name")) = FText::FromString(TEXT("Missing"));
		TestTrue(TEXT("A preset the library lacks raises and names it"), Call.CallAndCaptureErrors().Contains(TEXT("has no preset Missing in category Test")));
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyPresetToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<UEaseCurveLibrary*>(TEXT("Library")) = Library.Get();
		Call.Param<FText>(TEXT("Category")) = Category;
		TestTrue(TEXT("An empty name raises"), Call.CallAndCaptureErrors().Contains(TEXT("Category and Name must not be empty")));
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyPresetToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FText>(TEXT("Category")) = Category;
		Call.Param<FText>(TEXT("Name")) = Name;
		TestTrue(TEXT("A null library raises"), Call.CallAndCaptureErrors().Contains(TEXT("Library is None")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEaseCurveToolSubsystemRaisePathsTest,
	"Sequencer.EaseCurveTool.Subsystem.RaisePaths",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEaseCurveToolSubsystemRaisePathsTest::RunTest(const FString& Parameters)
{
	using namespace UE::EaseCurveTool::Tests;

	// FFrame::KismetExecutionMessage also logs the (empty) script call stack when called from native code.
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, -1);

	const FEaseCurveToolTestTransactor Transactor;
	const FEaseCurveToolTestSequencer Fixture;

	UEaseCurveToolSubsystem* const Subsystem = GEditor->GetEditorSubsystem<UEaseCurveToolSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	// A sequence no Sequencer edits is built the same way as the hosted one, so only the hosting differs
	const TStrongObjectPtr<ULevelSequence> UnopenedSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	UnopenedSequence->Initialize();

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = MakeTestTangents();
		TestTrue(TEXT("A null sequence raises"), Call.CallAndCaptureErrors().Contains(TEXT("Sequence is None")));
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = UnopenedSequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = MakeTestTangents();
		TestTrue(TEXT("A sequence no Sequencer edits raises"), Call.CallAndCaptureErrors().Contains(TEXT("No open Sequencer is focused on")));
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = UnopenedSequence.Get();
		TestTrue(TEXT("Reading the error of a sequence no Sequencer edits raises"), Call.CallAndCaptureErrors().Contains(TEXT("No open Sequencer is focused on")));
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = MakeTestTangents();
		TestTrue(TEXT("An apply with no key selected raises"), Call.CallAndCaptureErrors().Contains(TEXT("No selected float or double key in")));
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyTangents));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestTrue(TEXT("Reading the ease with no key selected raises"), Call.CallAndCaptureErrors().Contains(TEXT("has a key after it to ease to")));
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestTrue(TEXT("Reading the error with no key selected raises"), Call.CallAndCaptureErrors().Contains(TEXT("No key is selected in")));
	}

	// A key an ease cannot set is a selection with no answer, not a selection that shows no error
	if (!TestTrue(TEXT("The event key is selected"), Fixture.SelectEventKey()))
	{
		return false;
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestTrue(TEXT("Reading the error of an event key raises"), Call.CallAndCaptureErrors().Contains(TEXT("float or double channel")));
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyTangents));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestTrue(TEXT("Reading the ease of an event key raises"), Call.CallAndCaptureErrors().Contains(TEXT("No selected float or double key in")));
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = MakeTestTangents();
		TestTrue(TEXT("An apply to an event key raises"), Call.CallAndCaptureErrors().Contains(TEXT("No selected float or double key in")));
	}

	// A float key that cannot be eased is reported even when a key an ease ignores is selected with it
	if (!TestTrue(TEXT("The last key is selected with the event key"), Fixture.SelectKey(2)))
	{
		return false;
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestEqual(TEXT("Reading the error of a mixed selection raises nothing"), Call.CallAndCaptureErrors(), FString());
		TestEqual(TEXT("A mixed selection reports the float key's LastKey"), static_cast<int32>(Call.Param<EEaseCurveToolError>(TEXT("ReturnValue"))), static_cast<int32>(EEaseCurveToolError::LastKey));
	}

	Fixture.EmptyKeySelection();

	// A locked section refuses the write but not the reads
	if (!TestTrue(TEXT("The first key is selected"), Fixture.SelectKey(0)))
	{
		return false;
	}

	Fixture.Section->SetIsLocked(true);

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = MakeTestTangents();
		TestTrue(TEXT("An apply to a locked section raises"), Call.CallAndCaptureErrors().Contains(TEXT("locked and read-only")));
	}

	TestEqual(TEXT("The key in the locked section is left on its auto tangent"), static_cast<int32>(Fixture.GetKey(0).TangentMode), static_cast<int32>(RCTM_Auto));

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestEqual(TEXT("Reading the error of a locked section raises nothing"), Call.CallAndCaptureErrors(), FString());
	}

	Fixture.Section->SetIsLocked(false);
	Fixture.EmptyKeySelection();

	// A read-only movie scene refuses the write but not the reads
	if (!TestTrue(TEXT("The first key is selected"), Fixture.SelectKey(0)))
	{
		return false;
	}

	UMovieScene* const MovieScene = Fixture.Sequence->GetMovieScene();
	MovieScene->SetReadOnly(true);

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = MakeTestTangents();
		TestTrue(TEXT("An apply to a read-only movie scene raises"), Call.CallAndCaptureErrors().Contains(TEXT("movie scene is read-only")));
	}

	TestEqual(TEXT("The key in the read-only movie scene is left on its auto tangent"), static_cast<int32>(Fixture.GetKey(0).TangentMode), static_cast<int32>(RCTM_Auto));

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestEqual(TEXT("Reading the error of a read-only movie scene raises nothing"), Call.CallAndCaptureErrors(), FString());
	}

	MovieScene->SetReadOnly(false);
	Fixture.EmptyKeySelection();

	// A Sequencer opened read-only refuses the write, as its Curve Editor does, but not the reads
	{
		const FEaseCurveToolTestSequencer ReadOnlyFixture(/*bInReadOnly=*/true);
		if (!TestTrue(TEXT("The first key of the read-only Sequencer is selected"), ReadOnlyFixture.SelectKey(0)))
		{
			return false;
		}

		{
			FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
			Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = ReadOnlyFixture.Sequence.Get();
			Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = MakeTestTangents();
			TestTrue(TEXT("An apply in a read-only Sequencer raises"), Call.CallAndCaptureErrors().Contains(TEXT("read-only in the Sequencer")));
		}

		TestEqual(TEXT("The key in the read-only Sequencer is left on its auto tangent"), static_cast<int32>(ReadOnlyFixture.GetKey(0).TangentMode), static_cast<int32>(RCTM_Auto));

		{
			FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
			Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = ReadOnlyFixture.Sequence.Get();
			TestEqual(TEXT("Reading the error in a read-only Sequencer raises nothing"), Call.CallAndCaptureErrors(), FString());
		}
	}

	// A tangent that is not finite is refused before any key is read
	if (!TestTrue(TEXT("The first key is selected"), Fixture.SelectKey(0)))
	{
		return false;
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = FEaseCurveTangents(std::numeric_limits<double>::quiet_NaN(), 0.65, 0.0, 0.65);
		TestTrue(TEXT("An apply with a tangent that is not finite raises"), Call.CallAndCaptureErrors().Contains(TEXT("must be finite")));
	}

	TestEqual(TEXT("The key is left on its auto tangent after a refused tangent"), static_cast<int32>(Fixture.GetKey(0).TangentMode), static_cast<int32>(RCTM_Auto));
	Fixture.EmptyKeySelection();

	// A finite tangent that scales past the float a key holds is refused before any key is written
	if (!TestTrue(TEXT("The first key is selected"), Fixture.SelectKey(0)))
	{
		return false;
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = FEaseCurveTangents(1e6, 1e38, 0.0, 0.65);
		TestTrue(TEXT("An apply with a tangent that scales past a key's float raises"), Call.CallAndCaptureErrors().Contains(TEXT("exceed what a key tangent holds")));
	}

	TestEqual(TEXT("The key is left on its auto tangent after a tangent past the float range"), static_cast<int32>(Fixture.GetKey(0).TangentMode), static_cast<int32>(RCTM_Auto));
	Fixture.EmptyKeySelection();

	// A negative weight is refused rather than flipped into a different tangent by the scaling
	if (!TestTrue(TEXT("The first key is selected"), Fixture.SelectKey(0)))
	{
		return false;
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = FEaseCurveTangents(0.0, -0.5, 0.0, 0.65);
		TestTrue(TEXT("An apply with a negative weight raises"), Call.CallAndCaptureErrors().Contains(TEXT("must not be negative")));
	}

	TestEqual(TEXT("The key is left on its auto tangent after a negative weight"), static_cast<int32>(Fixture.GetKey(0).TangentMode), static_cast<int32>(RCTM_Auto));
	Fixture.EmptyKeySelection();

	// An ease in on a constant key would change nothing on its segment, so it is refused rather than reported as applied
	Fixture.SetKeyInterpMode(0, ERichCurveInterpMode::RCIM_Constant);
	if (!TestTrue(TEXT("The first key is selected"), Fixture.SelectKey(0)))
	{
		return false;
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = MakeTestTangents();
		Call.Param<EEaseCurveToolOperation>(TEXT("Operation")) = EEaseCurveToolOperation::In;
		TestTrue(TEXT("An ease in on a constant key raises"), Call.CallAndCaptureErrors().Contains(TEXT("ignores tangents")));
	}

	TestEqual(TEXT("The next key is untouched by the refused ease in"), static_cast<int32>(Fixture.GetKey(1).TangentMode), static_cast<int32>(RCTM_Auto));
	Fixture.SetKeyInterpMode(0, ERichCurveInterpMode::RCIM_Cubic);
	Fixture.EmptyKeySelection();

	// The last key has nothing after it to ease to
	if (!TestTrue(TEXT("The last key is selected"), Fixture.SelectKey(2)))
	{
		return false;
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = MakeTestTangents();
		TestTrue(TEXT("An apply to only the last key raises"), Call.CallAndCaptureErrors().Contains(TEXT("has a key after it to ease to")));
	}

	TestEqual(TEXT("The last key is left on its auto tangent"), static_cast<int32>(Fixture.GetKey(2).TangentMode), static_cast<int32>(RCTM_Auto));

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestEqual(TEXT("Reading the error of the last key raises nothing"), Call.CallAndCaptureErrors(), FString());
		TestEqual(TEXT("The last key reports LastKey"), static_cast<int32>(Call.Param<EEaseCurveToolError>(TEXT("ReturnValue"))), static_cast<int32>(EEaseCurveToolError::LastKey));
	}

	// A key on an auto tangent is not yet on an ease, which an apply then puts it on
	Fixture.EmptyKeySelection();
	if (!TestTrue(TEXT("The first key is selected"), Fixture.SelectKey(0)))
	{
		return false;
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestEqual(TEXT("Reading the error of an auto tangent key raises nothing"), Call.CallAndCaptureErrors(), FString());
		TestEqual(TEXT("An auto tangent key reports NoWeightedBrokenCubicTangents"), static_cast<int32>(Call.Param<EEaseCurveToolError>(TEXT("ReturnValue"))), static_cast<int32>(EEaseCurveToolError::NoWeightedBrokenCubicTangents));
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, ApplyTangentsToSelectedKeys));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		Call.Param<FEaseCurveTangents>(TEXT("Tangents")) = MakeTestTangents();
		TestEqual(TEXT("An apply to the first key raises nothing"), Call.CallAndCaptureErrors(), FString());
	}

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestEqual(TEXT("Reading the error of an eased key raises nothing"), Call.CallAndCaptureErrors(), FString());
		TestEqual(TEXT("An eased key reports None"), static_cast<int32>(Call.Param<EEaseCurveToolError>(TEXT("ReturnValue"))), static_cast<int32>(EEaseCurveToolError::None));
	}

	// A frame rate that is not positive is refused before the scaling would assert on it
	{
		const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
		MovieScene->SetDisplayRate(FFrameRate(0, 1));

		{
			FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
			Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
			TestTrue(TEXT("A display rate that is not positive raises"), Call.CallAndCaptureErrors().Contains(TEXT("must be positive")));
		}

		MovieScene->SetDisplayRate(DisplayRate);
	}

	// Two Sequencers editing the same sequence leave the caller's selection ambiguous
	{
		const TSharedRef<ISequencer> SecondSequencer = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer")).CreateSequencer(MakeTestSequencerInitParams(Fixture.Sequence.Get()));

		{
			FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
			Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
			TestTrue(TEXT("A sequence two Sequencers edit raises as ambiguous"), Call.CallAndCaptureErrors().Contains(TEXT("ambiguous")));
		}

		SecondSequencer->Close();
	}

	// A key deleted behind the selection no longer answers for it
	Fixture.EmptyKeySelection();
	if (!TestTrue(TEXT("The first key is selected"), Fixture.SelectKey(0)))
	{
		return false;
	}

	Fixture.Section->GetChannel().GetData().RemoveKey(0);

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestTrue(TEXT("Reading the error of a deleted key raises"), Call.CallAndCaptureErrors().Contains(TEXT("no longer exists")));
	}

	// A section removed from its track no longer answers for its keys, before the tree refresh drops their rows
	Fixture.EmptyKeySelection();
	if (!TestTrue(TEXT("The first remaining key is selected"), Fixture.SelectKey(0)))
	{
		return false;
	}

	UMovieSceneTrack* const Track = Fixture.Section->GetTypedOuter<UMovieSceneTrack>();
	Track->RemoveSection(*Fixture.Section);

	{
		FEaseCurveToolScriptCall Call(Subsystem, GET_FUNCTION_NAME_CHECKED(UEaseCurveToolSubsystem, GetSelectedKeyError));
		Call.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
		TestTrue(TEXT("Reading the error of a key on a removed section raises"), Call.CallAndCaptureErrors().Contains(TEXT("no longer in the sequence")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEaseCurveToolSubsystemAIToolTest,
	"AI.Sequencer.EaseCurveToolTools.SubsystemMethods",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEaseCurveToolSubsystemAIToolTest::RunTest(const FString& Parameters)
{
	const UClass* const SubsystemClass = UEaseCurveToolSubsystem::StaticClass();
	TestTrue(TEXT("Editor subsystem is a toolset provider"), SubsystemClass->ImplementsInterface(UToolsetProvider::StaticClass()));

	const IToolsetProvider* const Provider = Cast<IToolsetProvider>(SubsystemClass->GetDefaultObject());
	if (!TestNotNull(TEXT("Native provider"), Provider))
	{
		return false;
	}

	TestTrue(TEXT("Uses live instance dispatch"), Provider->UsesInstanceDispatch());
	TestEqual(TEXT("Dispatches to the editor-owned subsystem"), Provider->ResolveToolDispatchTarget()
		, static_cast<UObject*>(GEditor->GetEditorSubsystem<UEaseCurveToolSubsystem>()));

	const TSet<FName> WriteNames = { TEXT("ApplyTangentsToSelectedKeys"), TEXT("ApplyPresetToSelectedKeys") };
	const TSet<FName> ReadNames = { TEXT("GetSelectedKeyTangents"), TEXT("GetSelectedKeyError") };
	int32 ToolCount = 0;
	for (TFieldIterator<UFunction> Function(SubsystemClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
	{
		if (!Function->HasMetaData(TEXT("AICallable")))
		{
			continue;
		}

		++ToolCount;

		const FName Name = Function->GetFName();
		TestTrue(*FString::Printf(TEXT("%s is a reviewed tool"), *Name.ToString()), ReadNames.Contains(Name) || WriteNames.Contains(Name));
		TestTrue(*FString::Printf(TEXT("%s is Python callable"), *Name.ToString()), Function->HasMetaData(TEXT("PythonCallable")));
		TestFalse(*FString::Printf(TEXT("%s stays off the Blueprint surface"), *Name.ToString()), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		TestEqual(*FString::Printf(TEXT("%s access mode"), *Name.ToString()), Function->GetMetaData(TEXT("AIAccessMode"))
			, ReadNames.Contains(Name) ? FString(TEXT("Read")) : FString(TEXT("Write")));
	}

	TestEqual(TEXT("Every reviewed tool is AICallable"), ToolCount, ReadNames.Num() + WriteNames.Num());

	return true;
}

#endif
