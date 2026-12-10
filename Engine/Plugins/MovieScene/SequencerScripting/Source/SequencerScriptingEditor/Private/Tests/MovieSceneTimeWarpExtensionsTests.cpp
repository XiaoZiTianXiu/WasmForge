// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "ExtensionLibraries/MovieSceneTimeWarpExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneScriptingChannel.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneSkeletalAnimationTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "Variants/MovieScenePlayRateCurve.h"
#include "Variants/MovieSceneTimeWarpCurve.h"
#include "Variants/MovieSceneTimeWarpGetter.h"

BEGIN_DEFINE_SPEC(FMovieSceneTimeWarpExtensionsSpec, "AI.Sequencer.MovieSceneTimeWarpExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	UMovieSceneSkeletalAnimationSection* Section = nullptr;
	UMovieScene::FIsTrackClassAllowedEvent PreviousClassFilter;
END_DEFINE_SPEC(FMovieSceneTimeWarpExtensionsSpec)

void FMovieSceneTimeWarpExtensionsSpec::Define()
{
	BeforeEach([this]()
	{
		// A project's track class filter must not make track creation fail underneath the specs.
		PreviousClassFilter = UMovieScene::IsTrackClassAllowedEvent;
		UMovieScene::IsTrackClassAllowedEvent.BindLambda([](UClass*)
		{
			return true;
		});
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		UMovieSceneSkeletalAnimationTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneSkeletalAnimationTrack>();
		Section = CastChecked<UMovieSceneSkeletalAnimationSection>(Track->CreateNewSection());
		Track->AddSection(*Section);
		UMovieSceneSectionExtensions::SetRange(Section, 0, 48);
	});

	AfterEach([this]()
	{
		Section = nullptr;
		Sequence.Reset();
		UMovieScene::IsTrackClassAllowedEvent = PreviousClassFilter;
	});

	It("exposes the section time warp functions as Python-only tools", [this]()
	{
		UClass* LibraryClass = UMovieSceneTimeWarpExtensions::StaticClass();
		TestTrue(TEXT("Provider interface"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));
		const TSet<FName> ReadNames = { "GetTimeWarpClasses", "GetTimeWarpType", "GetCustomTimeWarpClass", "GetSectionPlayRate" };
		const TSet<FName> WriteNames = { "SetCustomTimeWarp", "SetSectionPlayRate" };
		int32 ToolCount = 0;
		for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			if (Function->HasMetaData("AICallable"))
			{
				++ToolCount;
				const FName Name = Function->GetFName();
				TestTrue(TEXT("Reviewed time warp tool"), ReadNames.Contains(Name) || WriteNames.Contains(Name));
				TestTrue(TEXT("Static"), Function->HasAnyFunctionFlags(FUNC_Static));
				TestFalse(TEXT("Not Blueprint callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
				TestTrue(TEXT("Python callable"), Function->HasMetaData("PythonCallable"));
				TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"), ReadNames.Contains(Name) ? FString(TEXT("Read")) : FString(TEXT("Write")));
			}
		}
		TestEqual(TEXT("Tool count"), ToolCount, 6);
	});

	It("lists the play rate and time warp curve classes without abstract ones", [this]()
	{
		const TArray<TSubclassOf<UMovieSceneTimeWarpGetter>> Classes = UMovieSceneTimeWarpExtensions::GetTimeWarpClasses();
		TestTrue(TEXT("Play rate curve"), Classes.Contains(UMovieScenePlayRateCurve::StaticClass()));
		TestTrue(TEXT("Time warp curve"), Classes.Contains(UMovieSceneTimeWarpCurve::StaticClass()));
		TestFalse(TEXT("No abstract base"), Classes.Contains(UMovieSceneTimeWarpGetter::StaticClass()));
	});

	It("assigns a time warp curve whose keys are exposed as a channel", [this]()
	{
		TestTrue(TEXT("Fixed rate by default"), UMovieSceneTimeWarpExtensions::GetTimeWarpType(Section) == EMovieSceneTimeWarpType::FixedPlayRate);
		TestNull(TEXT("No custom class by default"), UMovieSceneTimeWarpExtensions::GetCustomTimeWarpClass(Section).Get());

		UMovieSceneTimeWarpExtensions::SetCustomTimeWarp(Section, UMovieSceneTimeWarpCurve::StaticClass());
		TestTrue(TEXT("Custom type"), UMovieSceneTimeWarpExtensions::GetTimeWarpType(Section) == EMovieSceneTimeWarpType::Custom);
		TestEqual(TEXT("Custom class"), UMovieSceneTimeWarpExtensions::GetCustomTimeWarpClass(Section).Get(), UMovieSceneTimeWarpCurve::StaticClass());
		TestEqual(TEXT("Getter is owned by the sequence"), Section->Params.PlayRate.AsCustom()->GetOuter(), static_cast<UObject*>(Sequence.Get()));

		TestTrue(TEXT("Curve channel is listed"), UMovieSceneSectionExtensions::GetChannelNames(Section).Contains(TEXT("TimeWarp")));
		UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, TEXT("TimeWarp"));
		if (TestNotNull(TEXT("Curve channel"), Channel))
		{
			TestEqual(TEXT("Keyed as a double channel"), Channel->GetClass()->GetName(), FString(TEXT("MovieSceneScriptingDoubleChannel")));
			TestEqual(TEXT("Initial curve has start and end keys"), Channel->GetKeys().Num(), 2);
		}
	});

	It("assigns a play rate curve and returns to a fixed play rate", [this]()
	{
		UMovieSceneTimeWarpExtensions::SetCustomTimeWarp(Section, UMovieScenePlayRateCurve::StaticClass());
		TestTrue(TEXT("Play rate channel is listed"), UMovieSceneSectionExtensions::GetChannelNames(Section).Contains(TEXT("PlayRate")));

		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneTimeWarpExtensions::GetSectionPlayRate(Section);
		});
		TestTrue(TEXT("No fixed rate while custom"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("does not use a fixed play rate")));

		UMovieSceneTimeWarpExtensions::SetSectionPlayRate(Section, 2.5);
		TestTrue(TEXT("Fixed type"), UMovieSceneTimeWarpExtensions::GetTimeWarpType(Section) == EMovieSceneTimeWarpType::FixedPlayRate);
		TestEqual(TEXT("Fixed rate"), UMovieSceneTimeWarpExtensions::GetSectionPlayRate(Section), 2.5);
		TestFalse(TEXT("Play rate channel removed"), UMovieSceneSectionExtensions::GetChannelNames(Section).Contains(TEXT("PlayRate")));
	});

	It("reads back a zero play rate as a held frame", [this]()
	{
		UMovieSceneTimeWarpExtensions::SetSectionPlayRate(Section, 0.0);
		TestTrue(TEXT("Held on a fixed time"), UMovieSceneTimeWarpExtensions::GetTimeWarpType(Section) == EMovieSceneTimeWarpType::FixedTime);

		double PlayRate = 1.0;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &PlayRate]()
		{
			PlayRate = UMovieSceneTimeWarpExtensions::GetSectionPlayRate(Section);
		});
		TestTrue(TEXT("No error"), Errors.IsEmpty());
		TestEqual(TEXT("Zero rate"), PlayRate, 0.0);
	});

	It("rejects sections without a time warp, invalid classes and non-finite rates", [this]()
	{
		UMovieSceneBoolTrack* BoolTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneBoolTrack>();
		UMovieSceneSection* BoolSection = BoolTrack->CreateNewSection();
		BoolTrack->AddSection(*BoolSection);

		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([BoolSection]()
		{
			UMovieSceneTimeWarpExtensions::GetTimeWarpType(BoolSection);
			UMovieSceneTimeWarpExtensions::SetCustomTimeWarp(BoolSection, UMovieScenePlayRateCurve::StaticClass());
			UMovieSceneTimeWarpExtensions::SetSectionPlayRate(BoolSection, 1.0);
		});
		TestEqual(TEXT("One error per call"), Errors.Num(), 3);
		TestTrue(TEXT("No time warp errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("has no time warp")));

		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneTimeWarpExtensions::SetCustomTimeWarp(Section, nullptr);
			UMovieSceneTimeWarpExtensions::SetCustomTimeWarp(Section, UMovieSceneTimeWarpGetter::StaticClass());
		});
		TestEqual(TEXT("Invalid classes rejected"), Errors.Num(), 2);
		TestTrue(TEXT("Class errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("is not a time warp class")));

		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneTimeWarpExtensions::SetSectionPlayRate(Section, TNumericLimits<double>::Max() * 2.0);
		});
		TestTrue(TEXT("Infinite rate rejected"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("must be finite")));
		TestTrue(TEXT("Section unchanged"), UMovieSceneTimeWarpExtensions::GetTimeWarpType(Section) == EMovieSceneTimeWarpType::FixedPlayRate);

		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([]()
		{
			UMovieSceneTimeWarpExtensions::GetTimeWarpType(nullptr);
			UMovieSceneTimeWarpExtensions::GetCustomTimeWarpClass(nullptr);
			UMovieSceneTimeWarpExtensions::SetCustomTimeWarp(nullptr, UMovieScenePlayRateCurve::StaticClass());
			UMovieSceneTimeWarpExtensions::GetSectionPlayRate(nullptr);
			UMovieSceneTimeWarpExtensions::SetSectionPlayRate(nullptr, 1.0);
		});
		TestEqual(TEXT("One error per null call"), Errors.Num(), 5);
		TestTrue(TEXT("Null errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("null section")));
	});

	It("records a custom time warp in the caller's transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		// Keeps the original undo buffer referenced while the guard swaps it out.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneTimeWarpExtensionsTests", "SetTimeWarp", "Set time warp"));
			UMovieSceneTimeWarpExtensions::SetCustomTimeWarp(Section, UMovieScenePlayRateCurve::StaticClass());
		}
		TestTrue(TEXT("Custom after set"), UMovieSceneTimeWarpExtensions::GetTimeWarpType(Section) == EMovieSceneTimeWarpType::Custom);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Fixed after undo"), UMovieSceneTimeWarpExtensions::GetTimeWarpType(Section) == EMovieSceneTimeWarpType::FixedPlayRate);
	});
}

#endif
