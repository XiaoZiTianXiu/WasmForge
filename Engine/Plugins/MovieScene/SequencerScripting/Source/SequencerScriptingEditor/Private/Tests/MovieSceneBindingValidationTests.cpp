// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneBindingExtensions.h"
#include "ExtensionLibraries/MovieSceneSequenceExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Bindings/MovieSceneSpawnableBinding.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "MovieSceneSpawnable.h"
#include "Internationalization/Text.h"
#include "Engine/StaticMeshActor.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneFolder.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieSceneSequenceID.h"
#include "MovieSceneTrack.h"
#include "ScopedTransaction.h"
#include "MovieScenePossessable.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::SequencerScripting::Tests
{
	int32 CountBindings(const UMovieScene* MovieScene)
	{
		return MovieScene->GetBindings().Num();
	}
}

BEGIN_DEFINE_SPEC(FMovieSceneBindingValidationSpec, "SequencerScripting.MovieSceneBindingValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<ULevelSequence> OtherSequence;
	FMovieSceneBindingProxy Binding;
	FMovieSceneBindingProxy OtherBinding;
END_DEFINE_SPEC(FMovieSceneBindingValidationSpec)

void FMovieSceneBindingValidationSpec::Define()
{
	using namespace UE::SequencerScripting::Tests;

	BeforeEach([this]()
	{
		// FFrame::KismetExecutionMessage also logs the (empty) script call stack when called from native code.
		AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, -1);
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		OtherSequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		OtherSequence->Initialize();
		Binding = FMovieSceneBindingProxy(Sequence->GetMovieScene()->AddPossessable(TEXT("Internal"), AStaticMeshActor::StaticClass()), Sequence.Get());
		OtherBinding = FMovieSceneBindingProxy(Sequence->GetMovieScene()->AddPossessable(TEXT("Other"), AStaticMeshActor::StaticClass()), Sequence.Get());
	});

	AfterEach([this]()
	{
		Binding = FMovieSceneBindingProxy();
		OtherBinding = FMovieSceneBindingProxy();
		Sequence.Reset();
		OtherSequence.Reset();
	});

	It("reports unresolved binding proxies without mutating while IsValid stays false", [this]()
	{
		const FMovieSceneBindingProxy Stale(FGuid::NewGuid(), Sequence.Get());
		UMovieSceneTrack* Existing = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
		const FText OriginalName = UMovieSceneBindingExtensions::GetDisplayName(Binding);
		AddExpectedErrorPlain(TEXT("Cannot find the requested movie scene binding"), EAutomationExpectedErrorFlags::Contains, 8);

		TestFalse(TEXT("Stale proxy is invalid"), UMovieSceneBindingExtensions::IsValid(Stale));
		TestTrue(TEXT("Invalid name result empty"), UMovieSceneBindingExtensions::GetDisplayName(Stale).IsEmpty());
		TestTrue(TEXT("Invalid tracks result empty"), UMovieSceneBindingExtensions::GetTracks(Stale).IsEmpty());
		TestTrue(TEXT("Invalid filter result empty"), UMovieSceneBindingExtensions::FindTracksByType(Stale, UMovieSceneBoolTrack::StaticClass()).IsEmpty());
		TestTrue(TEXT("Invalid children result empty"), UMovieSceneBindingExtensions::GetChildPossessables(Stale).IsEmpty());
		UMovieSceneBindingExtensions::SetDisplayName(Stale, FText::FromString(TEXT("Blocked")));
		TestNull(TEXT("Invalid AddTrack result"), UMovieSceneBindingExtensions::AddTrack(Stale, UMovieSceneBoolTrack::StaticClass()));
		UMovieSceneBindingExtensions::RemoveTrack(Stale, Existing);
		UMovieSceneBindingExtensions::Remove(Stale);

		TestTrue(TEXT("Valid binding retained"), UMovieSceneBindingExtensions::IsValid(Binding));
		TestTrue(TEXT("Valid track retained"), UMovieSceneBindingExtensions::GetTracks(Binding).Contains(Existing));
		TestEqual(TEXT("Only the existing track remains"), UMovieSceneBindingExtensions::GetTracks(Binding).Num(), 1);
		TestEqual(TEXT("Display name unchanged"), UMovieSceneBindingExtensions::GetDisplayName(Binding).ToString(), OriginalName.ToString());
		TestEqual(TEXT("Both bindings retained"), CountBindings(Sequence->GetMovieScene()), 2);
	});

	It("reports a proxy with no sequence or an invalid GUID", [this]()
	{
		AddExpectedErrorPlain(TEXT("Cannot find the requested movie scene binding"), EAutomationExpectedErrorFlags::Contains, 2);
		TestTrue(TEXT("Null sequence result empty"), UMovieSceneBindingExtensions::GetTracks(FMovieSceneBindingProxy()).IsEmpty());
		TestTrue(TEXT("Invalid GUID result empty"), UMovieSceneBindingExtensions::GetTracks(FMovieSceneBindingProxy(FGuid(), Sequence.Get())).IsEmpty());
		TestTrue(TEXT("Valid binding still resolves"), UMovieSceneBindingExtensions::IsValid(Binding));
		TestEqual(TEXT("Both bindings retained"), CountBindings(Sequence->GetMovieScene()), 2);
	});

	It("removes only a track attached to the requested binding", [this]()
	{
		UMovieSceneTrack* Owned = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
		UMovieSceneTrack* SameSceneOther = UMovieSceneBindingExtensions::AddTrack(OtherBinding, UMovieSceneBoolTrack::StaticClass());
		const FMovieSceneBindingProxy ForeignBinding(OtherSequence->GetMovieScene()->AddPossessable(TEXT("Foreign"), AStaticMeshActor::StaticClass()), OtherSequence.Get());
		UMovieSceneTrack* ForeignTrack = UMovieSceneBindingExtensions::AddTrack(ForeignBinding, UMovieSceneBoolTrack::StaticClass());
		UMovieSceneTrack* RootTrack = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());

		AddExpectedErrorPlain(TEXT("Track is not attached to the requested binding"), EAutomationExpectedErrorFlags::Contains, 4);
		UMovieSceneBindingExtensions::RemoveTrack(Binding, SameSceneOther);
		UMovieSceneBindingExtensions::RemoveTrack(Binding, ForeignTrack);
		UMovieSceneBindingExtensions::RemoveTrack(Binding, RootTrack);

		TestTrue(TEXT("Owned track retained"), UMovieSceneBindingExtensions::GetTracks(Binding).Contains(Owned));
		TestTrue(TEXT("Other binding retained"), UMovieSceneBindingExtensions::GetTracks(OtherBinding).Contains(SameSceneOther));
		TestTrue(TEXT("Foreign binding retained"), UMovieSceneBindingExtensions::GetTracks(ForeignBinding).Contains(ForeignTrack));
		TestTrue(TEXT("Root retained"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).Contains(RootTrack));

		UMovieSceneBindingExtensions::RemoveTrack(Binding, Owned);
		TestTrue(TEXT("Owned track removed"), UMovieSceneBindingExtensions::GetTracks(Binding).IsEmpty());
		TestTrue(TEXT("Other binding retained after removal"), UMovieSceneBindingExtensions::GetTracks(OtherBinding).Contains(SameSceneOther));

		UMovieSceneBindingExtensions::RemoveTrack(Binding, Owned);
		TestTrue(TEXT("Detached track cannot be removed again"), UMovieSceneBindingExtensions::GetTracks(Binding).IsEmpty());
		TestTrue(TEXT("Other binding still retained"), UMovieSceneBindingExtensions::GetTracks(OtherBinding).Contains(SameSceneOther));
	});

	It("reports removal of an already removed binding", [this]()
	{
		UMovieSceneBindingExtensions::Remove(Binding);
		TestFalse(TEXT("Binding removed"), UMovieSceneBindingExtensions::IsValid(Binding));
		TestEqual(TEXT("Only the other binding remains"), CountBindings(Sequence->GetMovieScene()), 1);

		AddExpectedErrorPlain(TEXT("Cannot find the requested movie scene binding"), EAutomationExpectedErrorFlags::Contains, 1);
		UMovieSceneBindingExtensions::Remove(Binding);
		TestTrue(TEXT("Other binding retained"), UMovieSceneBindingExtensions::IsValid(OtherBinding));
		TestEqual(TEXT("Binding count unchanged by the repeated removal"), CountBindings(Sequence->GetMovieScene()), 1);
	});

	for (bool bSpawnable : { false, true })
	{
	It(bSpawnable ? TEXT("removes a spawnable binding with its child bindings, tags and folder entry") : TEXT("removes a possessable binding with its child bindings, tags and folder entry"), [this, bSpawnable]()
	{
		if (!GEditor)
		{
			AddError(TEXT("The editor is required for transactions and spawning"));
			return;
		}

		UMovieScene* Scene = Sequence->GetMovieScene();
		ACineCameraActor* SpawnedCamera = nullptr;
		ON_SCOPE_EXIT
		{
			if (SpawnedCamera)
			{
				SpawnedCamera->Destroy();
			}
		};

		FGuid CameraID;
		if (bSpawnable)
		{
			UWorld* World = GEditor->GetEditorWorldContext().World();
			if (!TestNotNull(TEXT("Editor world"), World))
			{
				return;
			}
			SpawnedCamera = World->SpawnActor<ACineCameraActor>();
			if (!TestNotNull(TEXT("Spawned camera"), SpawnedCamera))
			{
				return;
			}
			UMovieSceneSequence* BaseSequence = Sequence.Get();
			CameraID = BaseSequence->CreateSpawnable(SpawnedCamera);
			if (!TestTrue(TEXT("Spawnable created"), CameraID.IsValid()) || !TestNotNull(TEXT("Spawnable binding"), Scene->FindBinding(CameraID)))
			{
				return;
			}
		}
		else
		{
			CameraID = Scene->AddPossessable(TEXT("Camera"), ACineCameraActor::StaticClass());
		}
		const FGuid ComponentID = Scene->AddPossessable(TEXT("CameraComponent"), UCineCameraComponent::StaticClass());
		Scene->FindPossessable(ComponentID)->SetParent(CameraID, Scene);
		if (FMovieSceneSpawnable* Spawnable = Scene->FindSpawnable(CameraID))
		{
			Spawnable->AddChildPossessable(ComponentID);
		}
		const FMovieSceneBindingProxy CameraBinding(CameraID, Sequence.Get());
		const FMovieSceneBindingProxy ComponentBinding(ComponentID, Sequence.Get());
		UMovieSceneTrack* CameraTrack = UMovieSceneBindingExtensions::AddTrack(CameraBinding, UMovieSceneBoolTrack::StaticClass());
		UMovieSceneTrack* OtherTrack = UMovieSceneBindingExtensions::AddTrack(OtherBinding, UMovieSceneBoolTrack::StaticClass());

		const UE::MovieScene::FFixedObjectBindingID CameraFixedID(CameraID, MovieSceneSequenceID::Root);
		const UE::MovieScene::FFixedObjectBindingID ComponentFixedID(ComponentID, MovieSceneSequenceID::Root);
		const UE::MovieScene::FFixedObjectBindingID OtherFixedID(OtherBinding.BindingID, MovieSceneSequenceID::Root);
		Scene->AddNewBindingTag(TEXT("CameraTag"));
		Scene->TagBinding(TEXT("CameraTag"), CameraFixedID);
		Scene->TagBinding(TEXT("CameraTag"), ComponentFixedID);
		Scene->TagBinding(TEXT("CameraTag"), OtherFixedID);

		UMovieSceneFolder* Folder = NewObject<UMovieSceneFolder>(Scene, NAME_None, RF_Transactional);
		Scene->AddRootFolder(Folder);
		Folder->AddChildObjectBinding(CameraID);
		Folder->AddChildObjectBinding(OtherBinding.BindingID);

		auto HasCustomSpawnableReference = [this](const FGuid& ID)
		{
			const FMovieSceneBindingReferences* References = static_cast<const UMovieSceneSequence*>(Sequence.Get())->GetBindingReferences();
			return References && References->HasBinding(ID) && Cast<UMovieSceneSpawnableBindingBase>(References->GetCustomBinding(ID, 0)) != nullptr;
		};
		auto HasAnyReference = [this](const FGuid& ID)
		{
			const FMovieSceneBindingReferences* References = static_cast<const UMovieSceneSequence*>(Sequence.Get())->GetBindingReferences();
			return References && References->HasBinding(ID);
		};
		TestEqual(TEXT("Camera has a custom spawnable binding reference only when spawnable"), HasCustomSpawnableReference(CameraID), bSpawnable);
		TestEqual(TEXT("Camera has a binding reference only when spawnable"), HasAnyReference(CameraID), bSpawnable);

		auto CountTagged = [Scene](const UE::MovieScene::FFixedObjectBindingID& ID)
		{
			int32 Count = 0;
			for (const TPair<FName, FMovieSceneObjectBindingIDs>& Pair : Scene->AllTaggedBindings())
			{
				for (const FMovieSceneObjectBindingID& Tagged : Pair.Value.IDs)
				{
					Count += Tagged.ReinterpretAsFixed() == ID ? 1 : 0;
				}
			}
			return Count;
		};

		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneBindingValidationTests", "RemoveBinding", "Remove binding"));
			UMovieSceneBindingExtensions::Remove(CameraBinding);
		}

		TestFalse(TEXT("Camera binding removed"), UMovieSceneBindingExtensions::IsValid(CameraBinding));
		TestFalse(TEXT("Component binding removed"), UMovieSceneBindingExtensions::IsValid(ComponentBinding));
		TestNull(TEXT("Camera binding data removed"), Scene->FindBinding(CameraID));
		TestNull(TEXT("Component binding data removed"), Scene->FindBinding(ComponentID));
		TestNull(TEXT("Component possessable removed"), Scene->FindPossessable(ComponentID));
		TestNull(TEXT("Camera possessable removed"), Scene->FindPossessable(CameraID));
		TestFalse(TEXT("Camera binding reference removed"), HasAnyReference(CameraID));
		TestFalse(TEXT("Component binding reference removed"), HasAnyReference(ComponentID));
		TestEqual(TEXT("Camera tag removed"), CountTagged(CameraFixedID), 0);
		TestEqual(TEXT("Component tag removed"), CountTagged(ComponentFixedID), 0);
		TestEqual(TEXT("Unrelated tag retained"), CountTagged(OtherFixedID), 1);
		TestFalse(TEXT("Folder entry removed"), Folder->GetChildObjectBindings().Contains(CameraID));
		TestEqual(TEXT("Unrelated folder entry retained"), Folder->GetChildObjectBindings().Num(), 1);
		TestTrue(TEXT("Unrelated folder entry is the other binding"), Folder->GetChildObjectBindings().Contains(OtherBinding.BindingID));
		TestTrue(TEXT("Unrelated binding retained"), UMovieSceneBindingExtensions::IsValid(OtherBinding));
		TestTrue(TEXT("Unrelated track retained"), UMovieSceneBindingExtensions::GetTracks(OtherBinding).Contains(OtherTrack));
		TestEqual(TEXT("Only the fixture bindings remain"), CountBindings(Scene), 2);

		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Camera binding restored"), UMovieSceneBindingExtensions::IsValid(CameraBinding));
		TestTrue(TEXT("Component binding restored"), UMovieSceneBindingExtensions::IsValid(ComponentBinding));
		TestTrue(TEXT("Component parent restored"), Scene->FindPossessable(ComponentID) && Scene->FindPossessable(ComponentID)->GetParent() == CameraID);
		TestTrue(TEXT("Camera track restored"), UMovieSceneBindingExtensions::GetTracks(CameraBinding).Contains(CameraTrack));
		TestEqual(TEXT("Camera tag restored"), CountTagged(CameraFixedID), 1);
		TestEqual(TEXT("Component tag restored"), CountTagged(ComponentFixedID), 1);
		TestEqual(TEXT("Unrelated tag still present"), CountTagged(OtherFixedID), 1);
		TestTrue(TEXT("Folder entry restored"), Folder->GetChildObjectBindings().Contains(CameraID));
		TestEqual(TEXT("Folder entries restored"), Folder->GetChildObjectBindings().Num(), 2);
		TestEqual(TEXT("Camera custom spawnable binding reference restored"), HasCustomSpawnableReference(CameraID), bSpawnable);
		TestEqual(TEXT("Camera binding reference restored"), HasAnyReference(CameraID), bSpawnable);
	});
	}

	for (bool bTwoBindingCycle : { false, true })
	{
	It(bTwoBindingCycle ? TEXT("removes two bindings that are each other's parent") : TEXT("removes a binding that is its own parent"), [this, bTwoBindingCycle]()
	{
		if (!GEditor)
		{
			AddError(TEXT("The editor is required for transactions"));
			return;
		}

		UMovieScene* Scene = Sequence->GetMovieScene();
		const FGuid FirstID = Scene->AddPossessable(TEXT("First"), ACineCameraActor::StaticClass());
		const FGuid SecondID = Scene->AddPossessable(TEXT("Second"), UCineCameraComponent::StaticClass());
		Scene->FindPossessable(FirstID)->SetParent(bTwoBindingCycle ? SecondID : FirstID, Scene);
		if (bTwoBindingCycle)
		{
			Scene->FindPossessable(SecondID)->SetParent(FirstID, Scene);
		}
		const FMovieSceneBindingProxy FirstBinding(FirstID, Sequence.Get());
		const FMovieSceneBindingProxy SecondBinding(SecondID, Sequence.Get());
		const int32 BindingCountBefore = CountBindings(Scene);

		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneBindingValidationTests", "RemoveCyclicBinding", "Remove cyclic binding"));
			UMovieSceneBindingExtensions::Remove(FirstBinding);
		}

		TestFalse(TEXT("First binding removed"), UMovieSceneBindingExtensions::IsValid(FirstBinding));
		TestEqual(TEXT("Second binding removed only when it is in the cycle"), UMovieSceneBindingExtensions::IsValid(SecondBinding), !bTwoBindingCycle);
		TestEqual(TEXT("Removed binding count"), CountBindings(Scene), BindingCountBefore - (bTwoBindingCycle ? 2 : 1));
		TestTrue(TEXT("Unrelated binding retained"), UMovieSceneBindingExtensions::IsValid(Binding) && UMovieSceneBindingExtensions::IsValid(OtherBinding));

		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("First binding restored"), UMovieSceneBindingExtensions::IsValid(FirstBinding));
		TestTrue(TEXT("Second binding restored"), UMovieSceneBindingExtensions::IsValid(SecondBinding));
		TestEqual(TEXT("Binding count restored"), CountBindings(Scene), BindingCountBefore);
		TestTrue(TEXT("First binding parent restored"), Scene->FindPossessable(FirstID) && Scene->FindPossessable(FirstID)->GetParent() == (bTwoBindingCycle ? SecondID : FirstID));
	});
	}

	It("rejects a null or non-track class filter", [this]()
	{
		UMovieSceneTrack* Existing = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
		AddExpectedErrorPlain(TEXT("FindTracksByType requires a movie scene track class"), EAutomationExpectedErrorFlags::Contains, 1);
		TestTrue(TEXT("Null class filter rejected"), UMovieSceneBindingExtensions::FindTracksByType(Binding, TSubclassOf<UMovieSceneTrack>()).IsEmpty());
		const TArray<UMovieSceneTrack*> Found = UMovieSceneBindingExtensions::FindTracksByType(Binding, UMovieSceneBoolTrack::StaticClass());
		TestEqual(TEXT("Valid filter finds exactly the track"), Found.Num(), 1);
		TestTrue(TEXT("Valid filter finds the track"), Found.Contains(Existing));
		TestTrue(TEXT("Other binding has no match"), UMovieSceneBindingExtensions::FindTracksByType(OtherBinding, UMovieSceneBoolTrack::StaticClass()).IsEmpty());
		TestEqual(TEXT("Track retained"), UMovieSceneBindingExtensions::GetTracks(Binding).Num(), 1);
	});

	It("reads and edits a valid binding", [this]()
	{
		UMovieSceneBindingExtensions::SetDisplayName(Binding, FText::FromString(TEXT("Renamed")));
		TestEqual(TEXT("Binding renamed"), UMovieSceneBindingExtensions::GetDisplayName(Binding).ToString(), FString(TEXT("Renamed")));
		TestNotEqual(TEXT("Other binding name untouched"), UMovieSceneBindingExtensions::GetDisplayName(OtherBinding).ToString(), FString(TEXT("Renamed")));

		UMovieSceneTrack* Added = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
		if (TestNotNull(TEXT("Track added"), Added))
		{
			TestTrue(TEXT("Track owned by the binding"), Added->GetOuter() == Sequence->GetMovieScene());
			TestEqual(TEXT("Binding has one track"), UMovieSceneBindingExtensions::GetTracks(Binding).Num(), 1);
			TestTrue(TEXT("Binding has the track"), UMovieSceneBindingExtensions::GetTracks(Binding).Contains(Added));
			TestTrue(TEXT("Other binding has no track"), UMovieSceneBindingExtensions::GetTracks(OtherBinding).IsEmpty());
		}

		Sequence->GetMovieScene()->FindPossessable(OtherBinding.BindingID)->SetParent(Binding.BindingID, Sequence->GetMovieScene());
		const TArray<FMovieSceneBindingProxy> Children = UMovieSceneBindingExtensions::GetChildPossessables(Binding);
		TestEqual(TEXT("One child"), Children.Num(), 1);
		if (Children.Num() == 1)
		{
			TestTrue(TEXT("Child is the other binding"), Children[0] == OtherBinding);
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
