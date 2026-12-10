// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneBindingTagExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/StaticMeshActor.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(FMovieSceneBindingTagValidationSpec, "SequencerScripting.MovieSceneBindingTagValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<ULevelSequence> SequenceWithoutMovieScene;
	FMovieSceneBindingProxy Binding;
END_DEFINE_SPEC(FMovieSceneBindingTagValidationSpec)

void FMovieSceneBindingTagValidationSpec::Define()
{
	BeforeEach([this]()
	{
		// FFrame::KismetExecutionMessage also logs the (empty) script call stack when called from native code.
		AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, -1);
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		SequenceWithoutMovieScene.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Binding = FMovieSceneBindingProxy(Sequence->GetMovieScene()->AddPossessable(TEXT("Tagged"), AStaticMeshActor::StaticClass()), Sequence.Get());
	});

	AfterEach([this]()
	{
		Binding = FMovieSceneBindingProxy();
		Sequence.Reset();
		SequenceWithoutMovieScene.Reset();
	});

	It("reports invalid binding GUIDs without creating tags", [this]()
	{
		const FMovieSceneBindingProxy InvalidBinding(FGuid(), Sequence.Get());
		AddExpectedErrorPlain(TEXT("Cannot access binding tags with an invalid binding GUID"), EAutomationExpectedErrorFlags::Contains, 3);
		TestTrue(TEXT("Invalid GUID result"), UMovieSceneBindingTagExtensions::GetBindingTags(InvalidBinding).IsEmpty());
		UMovieSceneBindingTagExtensions::TagBinding(InvalidBinding, "Invalid");
		UMovieSceneBindingTagExtensions::UntagBinding(InvalidBinding, "Invalid");
		TestTrue(TEXT("No tags created"), UMovieSceneBindingTagExtensions::GetAllBindingTags(Sequence.Get()).IsEmpty());
		TestTrue(TEXT("Valid binding untagged"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).IsEmpty());
	});

	It("reports sequences without a movie scene", [this]()
	{
		AddExpectedErrorPlain(TEXT("Cannot access binding tags on a sequence without a movie scene"), EAutomationExpectedErrorFlags::Contains, 5);
		const FMovieSceneBindingProxy Proxy(FGuid::NewGuid(), SequenceWithoutMovieScene.Get());
		TestTrue(TEXT("All tags empty"), UMovieSceneBindingTagExtensions::GetAllBindingTags(SequenceWithoutMovieScene.Get()).IsEmpty());
		TestTrue(TEXT("Binding tags empty"), UMovieSceneBindingTagExtensions::GetBindingTags(Proxy).IsEmpty());
		UMovieSceneBindingTagExtensions::TagBinding(Proxy, "Tag");
		UMovieSceneBindingTagExtensions::UntagBinding(Proxy, "Tag");
		UMovieSceneBindingTagExtensions::RemoveBindingTag(SequenceWithoutMovieScene.Get(), "Tag");
		TestTrue(TEXT("Sequence with a movie scene is unaffected"), UMovieSceneBindingTagExtensions::GetAllBindingTags(Sequence.Get()).IsEmpty());
		TestTrue(TEXT("Still no movie scene"), SequenceWithoutMovieScene->GetMovieScene() == nullptr);
	});

	It("still tags and untags a valid binding", [this]()
	{
		UMovieSceneBindingTagExtensions::TagBinding(Binding, "Tag");
		TestEqual(TEXT("One tag on the binding"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).Num(), 1);
		TestTrue(TEXT("Tagged"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).Contains(FName("Tag")));
		TestTrue(TEXT("Tag exists in the sequence"), UMovieSceneBindingTagExtensions::GetAllBindingTags(Sequence.Get()).Contains(FName("Tag")));
		UMovieSceneBindingTagExtensions::UntagBinding(Binding, "Tag");
		TestTrue(TEXT("Untagged"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).IsEmpty());
		UMovieSceneBindingTagExtensions::RemoveBindingTag(Sequence.Get(), "Tag");
		TestFalse(TEXT("Tag removed from the sequence"), UMovieSceneBindingTagExtensions::GetAllBindingTags(Sequence.Get()).Contains(FName("Tag")));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
