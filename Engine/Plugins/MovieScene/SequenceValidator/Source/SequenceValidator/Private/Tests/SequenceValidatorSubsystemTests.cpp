// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "Editor.h"
#include "HAL/IConsoleManager.h"
#include "IAssetTools.h"
#include "Internationalization/Text.h"
#include "ISequenceValidatorModule.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "Sections/MovieSceneAudioSection.h"
#include "Sections/MovieSceneSubSection.h"
#include "SequencerScriptingAccess.h"
#include "SequenceValidatorSubsystem.h"
#include "Tracks/MovieSceneAudioTrack.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Validation/SequenceValidationRule.h"

namespace UE::SequenceValidator::Tests
{
	// Rule names are display text, which a localized editor translates; the test knows the built-in rules by source string.
	FString GetRuleDisplayName(const TCHAR* SourceName)
	{
		const UE::Sequencer::ISequenceValidatorModule& ValidatorModule = FModuleManager::LoadModuleChecked<UE::Sequencer::ISequenceValidatorModule>("SequenceValidator");
		for (const UE::Sequencer::FSequenceValidationRuleInfo& RuleInfo : ValidatorModule.GetValidationRules())
		{
			if (FTextInspector::GetSourceStringRef(RuleInfo.RuleName) == SourceName)
			{
				return RuleInfo.RuleName.ToString();
			}
		}
		return FString();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceValidatorSubsystemValidateSequenceTests,
	"AI.Sequencer.SequenceValidatorTools.ValidateSequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSequenceValidatorSubsystemValidateSequenceTests::RunTest(const FString& Parameters)
{
	using UE::SequenceValidator::Tests::GetRuleDisplayName;

	USequenceValidatorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<USequenceValidatorSubsystem>() : nullptr;
	if (Subsystem == nullptr)
	{
		AddError(TEXT("The sequence validator subsystem is required"));
		return false;
	}

	const TArray<FSequenceValidationRuleDescription> Rules = Subsystem->GetValidationRules();
	for (const TCHAR* BuiltInRuleName : { TEXT("Duplicate Keys"), TEXT("Section Alignments"), TEXT("Unassigned Bindings/Assets"), TEXT("Whole Section Ranges") })
	{
		const FString DisplayName = GetRuleDisplayName(BuiltInRuleName);
		const FSequenceValidationRuleDescription* Rule = Rules.FindByPredicate(
			[&DisplayName](const FSequenceValidationRuleDescription& Candidate) { return Candidate.Name == DisplayName; });
		TestTrue(FString::Printf(TEXT("The '%s' rule is listed with a description"), BuiltInRuleName), !DisplayName.IsEmpty() && Rule && !Rule->Description.IsEmpty());
	}
	const FString UnassignedRuleName = GetRuleDisplayName(TEXT("Unassigned Bindings/Assets"));
	const FString WholeSectionRangesRuleName = GetRuleDisplayName(TEXT("Whole Section Ranges"));

	TStrongObjectPtr<ULevelSequence> CleanSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	CleanSequence->Initialize();
	TestEqual(TEXT("A sequence without problems has no findings"), Subsystem->ValidateSequence(CleanSequence.Get(), {}).Num(), 0);

	// The inner sequence has an audio section with no sound that starts on a sub-frame, under a sub section in the outer sequence.
	// It lives outside the transient package so that its asset access is checked, in a folder the test can hide.
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	const FName PermissionOwner(*FGuid::NewGuid().ToString());
	const FString InnerFolderPath = FString::Printf(TEXT("/Game/Automation/SequenceValidatorPermissions/%s"), *PermissionOwner.ToString());
	TStrongObjectPtr<ULevelSequence> InnerSequence(NewObject<ULevelSequence>(CreatePackage(*(InnerFolderPath + TEXT("/Inner"))), TEXT("Inner")));
	ON_SCOPE_EXIT
	{
		AssetTools.GetFolderPermissionList()->UnregisterOwner(PermissionOwner);
		UE::SequencerScripting::InvalidateAssetAccessCache();
		InnerSequence->GetOutermost()->SetDirtyFlag(false);
	};
	InnerSequence->Initialize();
	UMovieScene* InnerMovieScene = InnerSequence->GetMovieScene();
	// The default rates come from settings; these make tick 1 a sub-frame and one second a whole frame.
	InnerMovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
	InnerMovieScene->SetDisplayRate(FFrameRate(30, 1));
	const FFrameNumber OneSecond = InnerMovieScene->GetTickResolution().AsFrameNumber(1.0);
	UMovieSceneAudioTrack* AudioTrack = InnerMovieScene->AddTrack<UMovieSceneAudioTrack>();
	UMovieSceneAudioSection* AudioSection = CastChecked<UMovieSceneAudioSection>(AudioTrack->CreateNewSection());
	AudioSection->SetRange(TRange<FFrameNumber>(FFrameNumber(1), OneSecond));
	AudioTrack->AddSection(*AudioSection);

	TStrongObjectPtr<ULevelSequence> OuterSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	OuterSequence->Initialize();
	UMovieSceneSubTrack* SubTrack = OuterSequence->GetMovieScene()->AddTrack<UMovieSceneSubTrack>();
	UMovieSceneSubSection* SubSection = SubTrack->AddSequence(InnerSequence.Get(), FFrameNumber(0), OneSecond.Value);

	const TArray<FSequenceValidationFinding> UnassignedFindings = Subsystem->ValidateSequence(OuterSequence.Get(), { TEXT("Unassigned Bindings/Assets") });
	if (TestEqual(TEXT("Only the selected rule runs, and finds the section without a sound"), UnassignedFindings.Num(), 1))
	{
		const FSequenceValidationFinding& Finding = UnassignedFindings[0];
		TestEqual(TEXT("The finding names its rule"), Finding.RuleName, UnassignedRuleName);
		TestEqual(TEXT("The finding is a warning"), Finding.Severity, ESequenceValidationSeverity::Warning);
		TestFalse(TEXT("The finding has a message"), Finding.Message.IsEmpty());
		TestEqual(TEXT("The finding targets the audio section"), Finding.Target.Get(), static_cast<UObject*>(AudioSection));
		TestEqual(TEXT("The finding is in the subsequence"), Finding.Sequence.Get(), static_cast<UMovieSceneSequence*>(InnerSequence.Get()));
		TestTrue(TEXT("The trail leads through the sub section"), Finding.SubSectionTrail.Num() == 1 && Finding.SubSectionTrail[0] == SubSection);
	}

	// Rule names match regardless of case.
	const TArray<FSequenceValidationFinding> WholeFrameFindings = Subsystem->ValidateSequence(InnerSequence.Get(), { TEXT("whole section ranges") });
	if (TestEqual(TEXT("The sub-frame start is found"), WholeFrameFindings.Num(), 1))
	{
		const FSequenceValidationFinding& Finding = WholeFrameFindings[0];
		TestTrue(TEXT("The finding is at the section start, in ticks"), Finding.bHasLocalTime && Finding.LocalTime == FFrameTime(FFrameNumber(1)));
		TestTrue(TEXT("The trail is empty in the validated sequence"), Finding.SubSectionTrail.IsEmpty());
		TestEqual(TEXT("The finding is in the validated sequence"), Finding.Sequence.Get(), static_cast<UMovieSceneSequence*>(InnerSequence.Get()));
	}

	const TArray<FSequenceValidationFinding> AllFindings = Subsystem->ValidateSequence(InnerSequence.Get(), {});
	TestTrue(TEXT("No rule names runs every rule"),
		AllFindings.ContainsByPredicate([&UnassignedRuleName](const FSequenceValidationFinding& Finding) { return Finding.RuleName == UnassignedRuleName; })
		&& AllFindings.ContainsByPredicate([&WholeSectionRangesRuleName](const FSequenceValidationFinding& Finding) { return Finding.RuleName == WholeSectionRangesRuleName; }));

	// Synchronous validation must not wait forever for runners that were never started.
	{
		IConsoleVariable* MaxConcurrentTasks = IConsoleManager::Get().FindConsoleVariable(TEXT("SequenceValidation.MaxConcurrentTasks"));
		if (MaxConcurrentTasks == nullptr)
		{
			AddError(TEXT("The SequenceValidation.MaxConcurrentTasks cvar is missing"));
		}
		else
		{
			// Writing at the cvar's own set-by priority leaves it settable from wherever it was set before.
			const int32 PreviousMaxConcurrentTasks = MaxConcurrentTasks->GetInt();
			const EConsoleVariableFlags PreviousSetBy = static_cast<EConsoleVariableFlags>(MaxConcurrentTasks->GetFlags() & ECVF_SetByMask);
			ON_SCOPE_EXIT
			{
				MaxConcurrentTasks->Set(PreviousMaxConcurrentTasks, PreviousSetBy);
			};
			MaxConcurrentTasks->Set(0, PreviousSetBy);
			TestEqual(TEXT("Validation completes with no concurrent tasks configured"), Subsystem->ValidateSequence(InnerSequence.Get(), { TEXT("Whole Section Ranges") }).Num(), 1);
		}
	}

	// Top and Bottom are visible; Middle, between them, is in the folder hidden below.
	TStrongObjectPtr<ULevelSequence> BottomSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	BottomSequence->Initialize();
	UMovieSceneAudioTrack* BottomAudioTrack = BottomSequence->GetMovieScene()->AddTrack<UMovieSceneAudioTrack>();
	UMovieSceneSection* BottomAudioSection = BottomAudioTrack->CreateNewSection();
	BottomAudioSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), OneSecond));
	BottomAudioTrack->AddSection(*BottomAudioSection);

	TStrongObjectPtr<ULevelSequence> MiddleSequence(NewObject<ULevelSequence>(CreatePackage(*(InnerFolderPath + TEXT("/Middle"))), TEXT("Middle")));
	ON_SCOPE_EXIT
	{
		MiddleSequence->GetOutermost()->SetDirtyFlag(false);
	};
	MiddleSequence->Initialize();
	UMovieSceneSubSection* MiddleSubSection = MiddleSequence->GetMovieScene()->AddTrack<UMovieSceneSubTrack>()->AddSequence(BottomSequence.Get(), FFrameNumber(0), OneSecond.Value);

	TStrongObjectPtr<ULevelSequence> TopSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	TopSequence->Initialize();
	UMovieSceneSubSection* TopSubSection = TopSequence->GetMovieScene()->AddTrack<UMovieSceneSubTrack>()->AddSequence(MiddleSequence.Get(), FFrameNumber(0), OneSecond.Value);

	const TArray<FSequenceValidationFinding> NestedFindings = Subsystem->ValidateSequence(TopSequence.Get(), { TEXT("Unassigned Bindings/Assets") });
	if (TestEqual(TEXT("The section two subsequences down is found"), NestedFindings.Num(), 1))
	{
		const FSequenceValidationFinding& Finding = NestedFindings[0];
		TestTrue(TEXT("The trail lists both sub sections, outermost first"),
			Finding.SubSectionTrail.Num() == 2 && Finding.SubSectionTrail[0] == TopSubSection && Finding.SubSectionTrail[1] == MiddleSubSection);
		TestEqual(TEXT("The finding is in the bottom sequence"), Finding.Sequence.Get(), static_cast<UMovieSceneSequence*>(BottomSequence.Get()));
	}

	AssetTools.GetFolderPermissionList()->AddDenyListItem(PermissionOwner, InnerFolderPath);
	UE::SequencerScripting::InvalidateAssetAccessCache();
	TestEqual(TEXT("Findings in a hidden subsequence are left out"), Subsystem->ValidateSequence(OuterSequence.Get(), { TEXT("Unassigned Bindings/Assets") }).Num(), 0);
	TestEqual(TEXT("Findings reached through a hidden subsequence are left out, even in a visible one"),
		Subsystem->ValidateSequence(TopSequence.Get(), { TEXT("Unassigned Bindings/Assets") }).Num(), 0);

	// Each rejection below logs its script message followed by an empty script call stack.
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, 3);

	AddExpectedErrorPlain(TEXT("The owning asset is not visible in this editor"), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("A hidden sequence has no findings"), Subsystem->ValidateSequence(InnerSequence.Get(), {}).Num(), 0);

	AddExpectedErrorPlain(TEXT("A valid sequence is required"), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("A null sequence has no findings"), Subsystem->ValidateSequence(nullptr, {}).Num(), 0);

	AddExpectedErrorPlain(TEXT("No validation rule is named 'Not A Rule'"), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("An unknown rule name has no findings"), Subsystem->ValidateSequence(OuterSequence.Get(), { TEXT("Not A Rule") }).Num(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
