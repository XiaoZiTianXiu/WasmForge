// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneFolderExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/StaticMeshActor.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneFolder.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(FMovieSceneFolderValidationSpec, "SequencerScripting.MovieSceneFolderValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<UMovieSceneFolder> Folder;
	TStrongObjectPtr<UMovieSceneFolder> Child;
	FMovieSceneBindingProxy Binding;
END_DEFINE_SPEC(FMovieSceneFolderValidationSpec)

void FMovieSceneFolderValidationSpec::Define()
{
	BeforeEach([this]()
	{
		// FFrame::KismetExecutionMessage also logs the (empty) script call stack when called from native code.
		AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, -1);
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		Folder.Reset(NewObject<UMovieSceneFolder>(MovieScene));
		Child.Reset(NewObject<UMovieSceneFolder>(MovieScene));
		Binding = FMovieSceneBindingProxy(MovieScene->AddPossessable(TEXT("Bound"), AStaticMeshActor::StaticClass()), Sequence.Get());
	});

	AfterEach([this]()
	{
		Binding = FMovieSceneBindingProxy();
		Folder.Reset();
		Child.Reset();
		Sequence.Reset();
	});

	for (bool bAdd : { true, false })
	{
		It(bAdd ? TEXT("rejects invalid GUID additions without changing bindings") : TEXT("rejects invalid GUID removals without changing bindings"), [this, bAdd]()
		{
			Folder->AddChildObjectBinding(Binding.BindingID);
			AddExpectedErrorPlain(bAdd
				? TEXT("Cannot call AddChildObjectBinding with an invalid binding GUID")
				: TEXT("Cannot call RemoveChildObjectBinding with an invalid binding GUID"), EAutomationExpectedErrorFlags::Contains, 1);

			const bool bResult = bAdd
				? UMovieSceneFolderExtensions::AddChildObjectBinding(Folder.Get(), FMovieSceneBindingProxy())
				: UMovieSceneFolderExtensions::RemoveChildObjectBinding(Folder.Get(), FMovieSceneBindingProxy());

			TestFalse(TEXT("Safe default"), bResult);
			TestTrue(TEXT("Existing binding unchanged"), Folder->GetChildObjectBindings().Contains(Binding.BindingID));
			TestEqual(TEXT("Binding count unchanged"), Folder->GetChildObjectBindings().Num(), 1);
		});
	}

	It("adds and removes a valid binding", [this]()
	{
		TestTrue(TEXT("Add succeeds"), UMovieSceneFolderExtensions::AddChildObjectBinding(Folder.Get(), Binding));
		TestEqual(TEXT("One binding"), Folder->GetChildObjectBindings().Num(), 1);
		TestTrue(TEXT("Binding added"), Folder->GetChildObjectBindings().Contains(Binding.BindingID));
		TestTrue(TEXT("Remove succeeds"), UMovieSceneFolderExtensions::RemoveChildObjectBinding(Folder.Get(), Binding));
		TestTrue(TEXT("Binding removed"), Folder->GetChildObjectBindings().IsEmpty());
	});

	It("adds a non-ancestor child folder", [this]()
	{
		TestTrue(TEXT("Add succeeds"), UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), Child.Get()));
		TestEqual(TEXT("One child"), Folder->GetChildFolders().Num(), 1);
		TestTrue(TEXT("Child added"), Folder->GetChildFolders().Contains(Child.Get()));
		TestTrue(TEXT("Child has no children"), Child->GetChildFolders().IsEmpty());
	});

	It("rejects self-parenting and ancestor additions without changing membership", [this]()
	{
		AddExpectedErrorPlain(TEXT("Cannot add a folder to itself or one of its descendants"), EAutomationExpectedErrorFlags::Contains, 2);

		TestFalse(TEXT("Self-parenting rejected"), UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), Folder.Get()));
		TestTrue(TEXT("Self-parenting leaves children empty"), Folder->GetChildFolders().IsEmpty());
		TestTrue(TEXT("Self-parenting leaves the folder unparented"), !Folder->GetChildFolders().Contains(Folder.Get()));

		TestTrue(TEXT("Child added"), UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), Child.Get()));
		TestFalse(TEXT("Ancestor addition rejected"), UMovieSceneFolderExtensions::AddChildFolder(Child.Get(), Folder.Get()));
		TestEqual(TEXT("Parent membership retained"), Folder->GetChildFolders().Num(), 1);
		TestTrue(TEXT("Child membership unchanged"), Child->GetChildFolders().IsEmpty());
	});

	It("rejects a distant ancestor addition", [this]()
	{
		const TStrongObjectPtr<UMovieSceneFolder> Grandchild(NewObject<UMovieSceneFolder>(Sequence->GetMovieScene()));
		Folder->AddChildFolder(Child.Get());
		Child->AddChildFolder(Grandchild.Get());

		AddExpectedErrorPlain(TEXT("Cannot add a folder to itself or one of its descendants"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("Distant ancestor rejected"), UMovieSceneFolderExtensions::AddChildFolder(Grandchild.Get(), Folder.Get()));
		TestTrue(TEXT("Grandchild membership unchanged"), Grandchild->GetChildFolders().IsEmpty());
		TestEqual(TEXT("Folder membership unchanged"), Folder->GetChildFolders().Num(), 1);
		TestEqual(TEXT("Child membership unchanged"), Child->GetChildFolders().Num(), 1);
	});

	for (bool bHasMovieScene : { false, true })
	{
		It(bHasMovieScene ? TEXT("rejects a movie scene without an owning sequence") : TEXT("rejects a folder without an owning movie scene"), [this, bHasMovieScene]()
		{
			const TStrongObjectPtr<UMovieScene> OrphanScene(NewObject<UMovieScene>());
			const TStrongObjectPtr<UMovieSceneFolder> OrphanFolder(NewObject<UMovieSceneFolder>(bHasMovieScene ? static_cast<UObject*>(OrphanScene.Get()) : GetTransientPackage()));
			AddExpectedErrorPlain(bHasMovieScene
				? TEXT("Cannot call GetChildObjectBindings on a movie scene without an owning sequence")
				: TEXT("Cannot call GetChildObjectBindings on a folder without an owning movie scene"), EAutomationExpectedErrorFlags::Contains, 1);

			OrphanFolder->AddChildObjectBinding(Binding.BindingID);
			TestTrue(TEXT("Safe empty result"), UMovieSceneFolderExtensions::GetChildObjectBindings(OrphanFolder.Get()).IsEmpty());
			TestEqual(TEXT("Folder content untouched"), OrphanFolder->GetChildObjectBindings().Num(), 1);
		});
	}

	It("returns proxies for a folder owned through a sequence", [this]()
	{
		Folder->AddChildObjectBinding(Binding.BindingID);
		const TArray<FMovieSceneBindingProxy> Bindings = UMovieSceneFolderExtensions::GetChildObjectBindings(Folder.Get());
		TestEqual(TEXT("One binding"), Bindings.Num(), 1);
		if (Bindings.Num() == 1)
		{
			TestTrue(TEXT("Proxy matches"), Bindings[0] == Binding);
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
