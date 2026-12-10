// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Channels/MovieSceneDoublePerlinNoiseChannelContainer.h"
#include "Channels/MovieSceneFloatPerlinNoiseChannelContainer.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(FMovieSceneSectionChannelOverrideExtensionsSpec, "AI.Sequencer.MovieSceneSectionExtensions.ChannelOverrides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	UMovieScene3DTransformSection* TransformSection = nullptr;
	UMovieSceneFloatSection* FloatSection = nullptr;
	UMovieScene::FIsTrackClassAllowedEvent PreviousClassFilter;
END_DEFINE_SPEC(FMovieSceneSectionChannelOverrideExtensionsSpec)

void FMovieSceneSectionChannelOverrideExtensionsSpec::Define()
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
		UMovieScene3DTransformTrack* TransformTrack = Sequence->GetMovieScene()->AddTrack<UMovieScene3DTransformTrack>();
		TransformSection = CastChecked<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
		TransformTrack->AddSection(*TransformSection);
		UMovieSceneFloatTrack* FloatTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneFloatTrack>();
		FloatSection = CastChecked<UMovieSceneFloatSection>(FloatTrack->CreateNewSection());
		FloatTrack->AddSection(*FloatSection);
	});

	AfterEach([this]()
	{
		TransformSection = nullptr;
		FloatSection = nullptr;
		Sequence.Reset();
		UMovieScene::IsTrackClassAllowedEvent = PreviousClassFilter;
	});

	It("offers Perlin noise for transform and float channels", [this]()
	{
		const TArray<TSubclassOf<UMovieSceneChannelOverrideContainer>> TransformClasses = UMovieSceneSectionExtensions::GetChannelOverrideClasses(TransformSection, TEXT("Location.X"));
		TestTrue(TEXT("Double Perlin for a transform channel"), TransformClasses.Contains(UMovieSceneDoublePerlinNoiseChannelContainer::StaticClass()));
		TestFalse(TEXT("No float Perlin for a double channel"), TransformClasses.Contains(UMovieSceneFloatPerlinNoiseChannelContainer::StaticClass()));
		const TArray<TSubclassOf<UMovieSceneChannelOverrideContainer>> FloatClasses = UMovieSceneSectionExtensions::GetChannelOverrideClasses(FloatSection, NAME_None);
		TestTrue(TEXT("Float Perlin for the float channel"), FloatClasses.Contains(UMovieSceneFloatPerlinNoiseChannelContainer::StaticClass()));
	});

	It("overrides a channel with Perlin noise, edits it and removes it", [this]()
	{
		const FName ChannelName = TEXT("Rotation.Z");
		TestNull(TEXT("Not overridden initially"), UMovieSceneSectionExtensions::GetChannelOverrideClass(TransformSection, ChannelName).Get());

		UMovieSceneSectionExtensions::AddChannelOverride(TransformSection, ChannelName, UMovieSceneDoublePerlinNoiseChannelContainer::StaticClass());
		TestEqual(TEXT("Override class"), UMovieSceneSectionExtensions::GetChannelOverrideClass(TransformSection, ChannelName).Get(),
			UMovieSceneDoublePerlinNoiseChannelContainer::StaticClass());
		TestEqual(TEXT("Overridden names"), UMovieSceneSectionExtensions::GetOverriddenChannelNames(TransformSection), TArray<FName>({ ChannelName }));

		FPerlinNoiseParams Params(2.f, 15.0);
		Params.Offset = 3.f;
		UMovieSceneSectionExtensions::SetPerlinNoiseParams(TransformSection, ChannelName, Params);
		const FPerlinNoiseParams ReadBack = UMovieSceneSectionExtensions::GetPerlinNoiseParams(TransformSection, ChannelName);
		TestEqual(TEXT("Frequency"), ReadBack.Frequency, 2.f);
		TestEqual(TEXT("Amplitude"), ReadBack.Amplitude, 15.0);
		TestEqual(TEXT("Offset"), ReadBack.Offset, 3.f);

		UMovieSceneSectionExtensions::RemoveChannelOverride(TransformSection, ChannelName);
		TestNull(TEXT("Override removed"), UMovieSceneSectionExtensions::GetChannelOverrideClass(TransformSection, ChannelName).Get());
		TestTrue(TEXT("No overridden names"), UMovieSceneSectionExtensions::GetOverriddenChannelNames(TransformSection).IsEmpty());
	});

	It("overrides a float section's unnamed channel", [this]()
	{
		UMovieSceneSectionExtensions::AddChannelOverride(FloatSection, NAME_None, UMovieSceneFloatPerlinNoiseChannelContainer::StaticClass());
		TestEqual(TEXT("Override class"), UMovieSceneSectionExtensions::GetChannelOverrideClass(FloatSection, NAME_None).Get(),
			UMovieSceneFloatPerlinNoiseChannelContainer::StaticClass());
		const FPerlinNoiseParams Params(6.f, 0.5);
		UMovieSceneSectionExtensions::SetPerlinNoiseParams(FloatSection, NAME_None, Params);
		TestEqual(TEXT("Frequency"), UMovieSceneSectionExtensions::GetPerlinNoiseParams(FloatSection, NAME_None).Frequency, 6.f);
	});

	It("rejects unknown channels, unsupported sections and classes, and invalid parameters", [this]()
	{
		UMovieSceneBoolTrack* BoolTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneBoolTrack>();
		UMovieSceneSection* BoolSection = BoolTrack->CreateNewSection();
		BoolTrack->AddSection(*BoolSection);

		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, BoolSection]()
		{
			UMovieSceneSectionExtensions::GetChannelOverrideClasses(TransformSection, TEXT("NoSuchChannel"));
			UMovieSceneSectionExtensions::GetChannelOverrideClasses(BoolSection, NAME_None);
			UMovieSceneSectionExtensions::AddChannelOverride(TransformSection, TEXT("Location.X"), UMovieSceneFloatPerlinNoiseChannelContainer::StaticClass());
			UMovieSceneSectionExtensions::RemoveChannelOverride(TransformSection, TEXT("Location.X"));
			UMovieSceneSectionExtensions::GetPerlinNoiseParams(TransformSection, TEXT("Location.X"));
		});
		TestEqual(TEXT("One error per call"), Errors.Num(), 5);
		TestTrue(TEXT("Unknown channel"), UE::SequencerScripting::Tests::HasError(Errors, TEXT("no channel named NoSuchChannel")));
		TestTrue(TEXT("Unsupported section"), UE::SequencerScripting::Tests::HasError(Errors, TEXT("does not support channel overrides")));
		TestTrue(TEXT("Wrong override class"), UE::SequencerScripting::Tests::HasError(Errors, TEXT("cannot override channel Location.X")));
		TestTrue(TEXT("Not overridden"), UE::SequencerScripting::Tests::HasError(Errors, TEXT("Channel Location.X is not overridden")));
		TestTrue(TEXT("Rejected override not added"), UMovieSceneSectionExtensions::GetOverriddenChannelNames(TransformSection).IsEmpty());

		UMovieSceneSectionExtensions::AddChannelOverride(TransformSection, TEXT("Location.X"), UMovieSceneDoublePerlinNoiseChannelContainer::StaticClass());
		const FPerlinNoiseParams Before = UMovieSceneSectionExtensions::GetPerlinNoiseParams(TransformSection, TEXT("Location.X"));
		FPerlinNoiseParams Negative(-1.f, 1.0);
		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &Negative]()
		{
			UMovieSceneSectionExtensions::SetPerlinNoiseParams(TransformSection, TEXT("Location.X"), Negative);
		});
		TestTrue(TEXT("Negative frequency rejected"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("non-negative frequency")));
		TestEqual(TEXT("Parameters unchanged"), UMovieSceneSectionExtensions::GetPerlinNoiseParams(TransformSection, TEXT("Location.X")).Frequency, Before.Frequency);

		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([]()
		{
			UMovieSceneSectionExtensions::GetOverriddenChannelNames(nullptr);
			UMovieSceneSectionExtensions::GetChannelOverrideClasses(nullptr, NAME_None);
			UMovieSceneSectionExtensions::GetChannelOverrideClass(nullptr, NAME_None);
			UMovieSceneSectionExtensions::AddChannelOverride(nullptr, NAME_None, UMovieSceneFloatPerlinNoiseChannelContainer::StaticClass());
			UMovieSceneSectionExtensions::RemoveChannelOverride(nullptr, NAME_None);
			UMovieSceneSectionExtensions::GetPerlinNoiseParams(nullptr, NAME_None);
			UMovieSceneSectionExtensions::SetPerlinNoiseParams(nullptr, NAME_None, FPerlinNoiseParams());
		});
		TestEqual(TEXT("One error per null call"), Errors.Num(), 7);
		TestTrue(TEXT("Null errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("null section")));
	});

	It("records an override in the caller's transaction", [this]()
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
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSectionChannelOverrideExtensionsTests", "AddOverride", "Add override"));
			UMovieSceneSectionExtensions::AddChannelOverride(TransformSection, TEXT("Location.Y"), UMovieSceneDoublePerlinNoiseChannelContainer::StaticClass());
		}
		TestNotNull(TEXT("Overridden"), UMovieSceneSectionExtensions::GetChannelOverrideClass(TransformSection, TEXT("Location.Y")).Get());
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestNull(TEXT("Override undone"), UMovieSceneSectionExtensions::GetChannelOverrideClass(TransformSection, TEXT("Location.Y")).Get());
	});
}

#endif
