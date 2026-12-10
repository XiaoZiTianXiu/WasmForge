// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneBindingExtensions.h"
#include "ExtensionLibraries/MovieSceneSequenceExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Editor.h"
#include "Components/StaticMeshComponent.h"
#include "Editor/TransBuffer.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "IAssetTools.h"
#include "Internationalization/Text.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSpawnable.h"
#include "MovieSceneTrack.h"
#include "ScopedTransaction.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Class.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::SequencerScripting::Tests
{
	struct FBindingToolAssetFixture
	{
		FBindingToolAssetFixture()
			: Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/BindingToolPermissions/%s"), *Owner.ToString()))
		{
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), "Sequence", RF_Public | RF_Standalone));
			Sequence->Initialize();
			Binding = FMovieSceneBindingProxy(Sequence->GetMovieScene()->AddPossessable(TEXT("Internal"), AStaticMeshActor::StaticClass()), Sequence.Get());
			Track = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
			Package->SetDirtyFlag(false);
		}

		~FBindingToolAssetFixture()
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		FName Owner;
		FString FolderPath;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		FMovieSceneBindingProxy Binding;
		UMovieSceneTrack* Track = nullptr;
	};
}

BEGIN_DEFINE_SPEC(FMovieSceneBindingExtensionsSpec, "AI.Sequencer.MovieSceneBindingExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<ULevelSequence> OtherSequence;
	FMovieSceneBindingProxy Binding;
	FMovieSceneBindingProxy OtherBinding;
	UMovieScene::FIsTrackClassAllowedEvent PreviousClassFilter;
END_DEFINE_SPEC(FMovieSceneBindingExtensionsSpec)

void FMovieSceneBindingExtensionsSpec::Define()
{
	BeforeEach([this]()
	{
		PreviousClassFilter = UMovieScene::IsTrackClassAllowedEvent;
		UMovieScene::IsTrackClassAllowedEvent.BindLambda([](UClass*)
		{
			return true;
		});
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
		UMovieScene::IsTrackClassAllowedEvent = PreviousClassFilter;
	});

	It("exposes exactly nine selected static binding tools with unchanged Blueprint and Python flags", [this]()
	{
		UClass* LibraryClass = UMovieSceneBindingExtensions::StaticClass();
		TestTrue(TEXT("Provider interface"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));
		const TSet<FName> ReadNames = { "IsValid", "GetDisplayName", "GetTracks", "FindTracksByType", "GetChildPossessables" };
		const TSet<FName> WriteNames = { "SetDisplayName", "Remove", "AddTrack", "RemoveTrack" };
		int32 ToolCount = 0;
		for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			if (!Function->HasMetaData("AICallable"))
			{
				continue;
			}
			++ToolCount;
			const FName Name = Function->GetFName();
			TestTrue(TEXT("Only reviewed methods are exposed"), ReadNames.Contains(Name) || WriteNames.Contains(Name));
			TestTrue(TEXT("Static dispatch"), Function->HasAnyFunctionFlags(FUNC_Static));
			TestTrue(TEXT("Blueprint callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
			TestTrue(TEXT("Python extension method"), Function->HasMetaData("ScriptMethod"));
			TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"),
				ReadNames.Contains(Name) ? FString(TEXT("Read")) : FString(TEXT("Write")));
		}
		TestEqual(TEXT("Selected tool count"), ToolCount, 9);
		const UFunction* IsValidFunction = LibraryClass->FindFunctionByName("IsValid");
		if (TestNotNull(TEXT("IsValid reflected"), IsValidFunction))
		{
			TestTrue(TEXT("IsValid remains pure"), IsValidFunction->HasAnyFunctionFlags(FUNC_BlueprintPure));
		}
		const UFunction* SetDisplayNameFunction = LibraryClass->FindFunctionByName("SetDisplayName");
		if (TestNotNull(TEXT("SetDisplayName reflected"), SetDisplayNameFunction))
		{
			TestTrue(TEXT("SetDisplayName remains DevelopmentOnly"), SetDisplayNameFunction->HasMetaData("DevelopmentOnly"));
		}
	});

	It("checks proxy validity and resets an empty display label to the internal name", [this]()
	{
		TestTrue(TEXT("Existing binding valid"), UMovieSceneBindingExtensions::IsValid(Binding));
		TestFalse(TEXT("Default proxy invalid"), UMovieSceneBindingExtensions::IsValid(FMovieSceneBindingProxy()));
		TestFalse(TEXT("Stale GUID invalid"), UMovieSceneBindingExtensions::IsValid(FMovieSceneBindingProxy(FGuid::NewGuid(), Sequence.Get())));
		UMovieSceneBindingExtensions::SetDisplayName(Binding, FText::FromString(TEXT("Visible Label")));
		TestEqual(TEXT("Display label"), UMovieSceneBindingExtensions::GetDisplayName(Binding).ToString(), FString(TEXT("Visible Label")));
		TestEqual(TEXT("Internal name retained"), Sequence->GetMovieScene()->FindPossessable(Binding.BindingID)->GetName(), FString(TEXT("Internal")));
		UMovieSceneBindingExtensions::SetDisplayName(Binding, FText::GetEmpty());
		TestEqual(TEXT("Empty label resets override"), UMovieSceneBindingExtensions::GetDisplayName(Binding).ToString(), FString(TEXT("Internal")));
	});

	It("returns only binding tracks and filters derived classes", [this]()
	{
		UMovieSceneTrack* BoolTrack = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
		UMovieSceneTrack* FloatTrack = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneFloatTrack::StaticClass());
		UMovieSceneTrack* OtherTrack = UMovieSceneBindingExtensions::AddTrack(OtherBinding, UMovieSceneBoolTrack::StaticClass());
		UMovieSceneTrack* RootTrack = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		TestNotNull(TEXT("Bool binding track"), BoolTrack);
		TestNotNull(TEXT("Float binding track"), FloatTrack);
		TestNotNull(TEXT("Other binding track"), OtherTrack);
		TestNotNull(TEXT("Root track"), RootTrack);
		const TArray<UMovieSceneTrack*> Tracks = UMovieSceneBindingExtensions::GetTracks(Binding);
		if (!TestEqual(TEXT("Exactly two binding tracks"), Tracks.Num(), 2))
		{
			return;
		}
		TestTrue(TEXT("Bool track class"), BoolTrack->IsA<UMovieSceneBoolTrack>());
		TestTrue(TEXT("Float track class"), FloatTrack->IsA<UMovieSceneFloatTrack>());
		TestEqual(TEXT("Track owned by the movie scene"), BoolTrack->GetOuter(), static_cast<UObject*>(Sequence->GetMovieScene()));
		TestEqual(TEXT("Native binding order"), Tracks[0], BoolTrack);
		TestEqual(TEXT("Native binding order second"), Tracks[1], FloatTrack);
		TestFalse(TEXT("Other binding excluded"), Tracks.Contains(OtherTrack));
		TestFalse(TEXT("Root excluded"), Tracks.Contains(RootTrack));
		TestEqual(TEXT("Bool filter"), UMovieSceneBindingExtensions::FindTracksByType(Binding, UMovieSceneBoolTrack::StaticClass()).Num(), 1);
		TestEqual(TEXT("Base filter includes both derived tracks"), UMovieSceneBindingExtensions::FindTracksByType(Binding, UMovieSceneTrack::StaticClass()).Num(), 2);
	});

	It("removes a binding track and rejects null or unattached tracks", [this]()
	{
		UMovieSceneTrack* Owned = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
		const FMovieSceneBindingProxy ForeignBinding(OtherSequence->GetMovieScene()->AddPossessable(TEXT("Foreign"), AStaticMeshActor::StaticClass()), OtherSequence.Get());
		UMovieSceneTrack* ForeignTrack = UMovieSceneBindingExtensions::AddTrack(ForeignBinding, UMovieSceneBoolTrack::StaticClass());
		using namespace UE::SequencerScripting::Tests;
		const TArray<FString> Errors = CaptureScriptErrors([&]()
		{
			UMovieSceneBindingExtensions::RemoveTrack(Binding, ForeignTrack);
			UMovieSceneBindingExtensions::RemoveTrack(Binding, nullptr);
		});
		TestEqual(TEXT("One foreign ownership error and one null error"), Errors.Num(), 2);
		if (Errors.Num() == 2)
		{
			TestTrue(TEXT("Foreign track diagnostic"), Errors[0].Contains(TEXT("Track is not attached to the requested binding")));
			TestTrue(TEXT("Null track diagnostic"), Errors[1].Contains(TEXT("Cannot remove a null binding track")));
		}
		TestTrue(TEXT("Owned track retained"), UMovieSceneBindingExtensions::GetTracks(Binding).Contains(Owned));
		TestTrue(TEXT("Foreign binding retained"), UMovieSceneBindingExtensions::GetTracks(ForeignBinding).Contains(ForeignTrack));
		UMovieSceneBindingExtensions::RemoveTrack(Binding, Owned);
		TestTrue(TEXT("Owned track removed"), UMovieSceneBindingExtensions::GetTracks(Binding).IsEmpty());
	});

	It("returns direct possessable children with their owning sequence", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FGuid ChildID = Scene->AddPossessable(TEXT("Child"), AStaticMeshActor::StaticClass());
		const FGuid GrandchildID = Scene->AddPossessable(TEXT("Grandchild"), AStaticMeshActor::StaticClass());
		Scene->FindPossessable(ChildID)->SetParent(Binding.BindingID, Scene);
		Scene->FindPossessable(GrandchildID)->SetParent(ChildID, Scene);
		const TArray<FMovieSceneBindingProxy> Children = UMovieSceneBindingExtensions::GetChildPossessables(Binding);
		if (!TestEqual(TEXT("One direct child"), Children.Num(), 1))
		{
			return;
		}
		TestEqual(TEXT("Exact child GUID"), Children[0].BindingID, ChildID);
		TestEqual(TEXT("Owning sequence retained"), Children[0].Sequence.Get(), static_cast<UMovieSceneSequence*>(Sequence.Get()));
		TestFalse(TEXT("Grandchild excluded"), Children.Contains(FMovieSceneBindingProxy(GrandchildID, Sequence.Get())));
	});

	It("returns the spawnable's direct child GUIDs in the owning sequence", [this]()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			AddError(TEXT("Expected an editor world"));
			return;
		}
		AStaticMeshActor* Template = World->SpawnActor<AStaticMeshActor>();
		if (!TestNotNull(TEXT("Template actor"), Template))
		{
			return;
		}
		UPackage* LevelPackage = World->GetOutermost();
		const bool bLevelWasDirty = LevelPackage->IsDirty();
		ON_SCOPE_EXIT
		{
			if (IsValid(Template))
			{
				World->DestroyActor(Template);
			}
			LevelPackage->SetDirtyFlag(bLevelWasDirty);
		};
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!TestNotNull(TEXT("Engine cube mesh"), Cube))
		{
			return;
		}
		Template->GetStaticMeshComponent()->SetStaticMesh(Cube);
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FGuid SpawnableID = Scene->AddSpawnable(TEXT("Spawnable"), *Template);
		const FGuid ChildID = Scene->AddPossessable(TEXT("Child"), AStaticMeshActor::StaticClass());
		Scene->FindSpawnable(SpawnableID)->AddChildPossessable(ChildID);
		const FMovieSceneBindingProxy Spawnable(SpawnableID, Sequence.Get());
		const TArray<FMovieSceneBindingProxy> Children = UMovieSceneBindingExtensions::GetChildPossessables(Spawnable);
		if (!TestEqual(TEXT("One spawnable child"), Children.Num(), 1))
		{
			return;
		}
		TestEqual(TEXT("Spawnable child GUID"), Children[0].BindingID, ChildID);
		TestEqual(TEXT("Spawnable child sequence"), Children[0].Sequence.Get(), static_cast<UMovieSceneSequence*>(Sequence.Get()));
	});

	It("removes the selected binding without removing an unrelated binding", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		UMovieSceneTrack* Owned = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
		UMovieSceneTrack* Other = UMovieSceneBindingExtensions::AddTrack(OtherBinding, UMovieSceneBoolTrack::StaticClass());
		TestNotNull(TEXT("Selected track created"), Owned);
		TestNotNull(TEXT("Unrelated track created"), Other);
		UMovieSceneBindingExtensions::Remove(Binding);
		TestFalse(TEXT("Selected proxy invalid after removal"), UMovieSceneBindingExtensions::IsValid(Binding));
		TestNull(TEXT("Selected binding removed"), Scene->FindBinding(Binding.BindingID));
		TestTrue(TEXT("Unrelated binding retained"), UMovieSceneBindingExtensions::IsValid(OtherBinding));
		TestTrue(TEXT("Unrelated track retained"), UMovieSceneBindingExtensions::GetTracks(OtherBinding).Contains(Other));
	});

	It("enforces concrete classes, editor class filters, and scene read-only state", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		UMovieSceneTrack* Existing = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
		{
			TestNull(TEXT("Null class rejected"), UMovieSceneBindingExtensions::AddTrack(Binding, TSubclassOf<UMovieSceneTrack>()));
			TestNull(TEXT("Abstract class rejected"), UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneTrack::StaticClass()));
			TestTrue(TEXT("Null class filter rejected"), UMovieSceneBindingExtensions::FindTracksByType(Binding, TSubclassOf<UMovieSceneTrack>()).IsEmpty());
			UMovieScene::IsTrackClassAllowedEvent.BindLambda([](UClass*)
			{
				return false;
			});
			TestNull(TEXT("Editor filter rejected"), UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass()));
			UMovieScene::IsTrackClassAllowedEvent.BindLambda([](UClass*)
			{
				return true;
			});
			Scene->SetReadOnly(true);
			TestTrue(TEXT("Read-only scene still readable"), UMovieSceneBindingExtensions::GetTracks(Binding).Contains(Existing));
			UMovieSceneBindingExtensions::SetDisplayName(Binding, FText::FromString(TEXT("Blocked")));
			UMovieSceneBindingExtensions::RemoveTrack(Binding, Existing);
			TestNull(TEXT("Read-only scene blocks AddTrack"), UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass()));
			UMovieSceneBindingExtensions::Remove(Binding);
		});
		TestEqual(TEXT("Three class and one filter errors plus four write errors"), Errors.Num(), 8);
		if (Errors.Num() == 8)
		{
			TestTrue(TEXT("Null class diagnostic"), Errors[0].Contains(TEXT("AddTrack requires a concrete movie scene track class")));
			TestTrue(TEXT("Abstract class diagnostic"), Errors[1].Contains(TEXT("AddTrack requires a concrete movie scene track class")));
			TestTrue(TEXT("Null filter diagnostic"), Errors[2].Contains(TEXT("FindTracksByType requires a movie scene track class")));
			TestTrue(TEXT("Editor filter diagnostic"), Errors[3].Contains(TEXT("Failed to add a track of this type to the binding")));
			for (int32 Index = 4; Index < 8; ++Index)
			{
				TestTrue(TEXT("Read-only scene diagnostic"), Errors[Index].Contains(TEXT("The owning movie scene is read-only")));
			}
		}
		TestTrue(TEXT("Binding retained"), UMovieSceneBindingExtensions::IsValid(Binding));
		TestTrue(TEXT("Track retained"), UMovieSceneBindingExtensions::GetTracks(Binding).Contains(Existing));
		Scene->SetReadOnly(false);
	});

	It("reports every unresolved-binding call without changing the scene while IsValid stays false", [this]()
	{
		const FMovieSceneBindingProxy Stale(FGuid::NewGuid(), Sequence.Get());
		UMovieSceneTrack* Existing = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
		{
			TestFalse(TEXT("Stale proxy is invalid"), UMovieSceneBindingExtensions::IsValid(Stale));
			TestTrue(TEXT("Invalid name result empty"), UMovieSceneBindingExtensions::GetDisplayName(Stale).IsEmpty());
			TestTrue(TEXT("Invalid tracks result empty"), UMovieSceneBindingExtensions::GetTracks(Stale).IsEmpty());
			TestTrue(TEXT("Invalid filter result empty"), UMovieSceneBindingExtensions::FindTracksByType(Stale, UMovieSceneBoolTrack::StaticClass()).IsEmpty());
			TestTrue(TEXT("Invalid children result empty"), UMovieSceneBindingExtensions::GetChildPossessables(Stale).IsEmpty());
			UMovieSceneBindingExtensions::SetDisplayName(Stale, FText::FromString(TEXT("Blocked")));
			UMovieSceneBindingExtensions::RemoveTrack(Stale, Existing);
			UMovieSceneBindingExtensions::Remove(Stale);
			TestNull(TEXT("Invalid AddTrack result"), UMovieSceneBindingExtensions::AddTrack(Stale, UMovieSceneBoolTrack::StaticClass()));
		});
		TestEqual(TEXT("One error per unresolved-binding call"), Errors.Num(), 8);
		TestTrue(TEXT("Unresolved binding diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("Cannot find the requested movie scene binding")));
		TestTrue(TEXT("Valid binding retained"), UMovieSceneBindingExtensions::IsValid(Binding));
		TestTrue(TEXT("Valid track retained"), UMovieSceneBindingExtensions::GetTracks(Binding).Contains(Existing));
	});

	It("records binding label and track edits in the caller transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		// Holds the replaced transactor alive while the test buffer is installed.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		const FString OriginalLabel = UMovieSceneBindingExtensions::GetDisplayName(Binding).ToString();
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneBindingExtensionsTests", "EditBinding", "Edit binding"));
			UMovieSceneBindingExtensions::SetDisplayName(Binding, FText::FromString(TEXT("Undoable")));
			UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
		}
		TestEqual(TEXT("Label changed"), UMovieSceneBindingExtensions::GetDisplayName(Binding).ToString(), FString(TEXT("Undoable")));
		TestEqual(TEXT("Track added"), UMovieSceneBindingExtensions::GetTracks(Binding).Num(), 1);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Label undone"), UMovieSceneBindingExtensions::GetDisplayName(Binding).ToString(), OriginalLabel);
		TestTrue(TEXT("Track undone"), UMovieSceneBindingExtensions::GetTracks(Binding).IsEmpty());
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestEqual(TEXT("Label redone"), UMovieSceneBindingExtensions::GetDisplayName(Binding).ToString(), FString(TEXT("Undoable")));
		TestEqual(TEXT("Track redone"), UMovieSceneBindingExtensions::GetTracks(Binding).Num(), 1);
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("rejects hidden-asset binding reads and writes") : TEXT("allows read-only-asset binding reads but rejects writes"), [this, bHidden]()
		{
			UE::SequencerScripting::Tests::FBindingToolAssetFixture Restricted;
			TestNotNull(TEXT("Fixture track"), Restricted.Track);
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? IAssetTools::Get().GetFolderPermissionList()
				: IAssetTools::Get().GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
			Restricted.Package->SetDirtyFlag(false);
			using namespace UE::SequencerScripting::Tests;
			const TCHAR* Diagnostic = bHidden ? TEXT("The owning asset is not visible in this editor") : TEXT("The owning asset is read-only in this editor");
			bool bValid = false;
			FText Label;
			TArray<UMovieSceneTrack*> Tracks;
			TArray<UMovieSceneTrack*> Filtered;
			TArray<FMovieSceneBindingProxy> Children;
			const TArray<FString> ReadErrors = CaptureScriptErrors([&]()
			{
				bValid = UMovieSceneBindingExtensions::IsValid(Restricted.Binding);
				Label = UMovieSceneBindingExtensions::GetDisplayName(Restricted.Binding);
				Tracks = UMovieSceneBindingExtensions::GetTracks(Restricted.Binding);
				Filtered = UMovieSceneBindingExtensions::FindTracksByType(Restricted.Binding, UMovieSceneBoolTrack::StaticClass());
				Children = UMovieSceneBindingExtensions::GetChildPossessables(Restricted.Binding);
			});
			TestEqual(TEXT("Read errors"), ReadErrors.Num(), bHidden ? 5 : 0);
			TestTrue(TEXT("Hidden read diagnostic"), AllErrorsContain(ReadErrors, Diagnostic));
			TestEqual(TEXT("Validity visibility"), bValid, !bHidden);
			TestEqual(TEXT("Label visibility"), Label.IsEmpty(), bHidden);
			TestEqual(TEXT("Track visibility"), Tracks.Contains(Restricted.Track), !bHidden);
			TestEqual(TEXT("Filtered track visibility"), Filtered.Contains(Restricted.Track), !bHidden);
			TestTrue(TEXT("No fixture children"), Children.IsEmpty());
			const TArray<FString> WriteErrors = CaptureScriptErrors([&]()
			{
				UMovieSceneBindingExtensions::SetDisplayName(Restricted.Binding, FText::FromString(TEXT("Blocked")));
				TestNull(TEXT("AddTrack denied"), UMovieSceneBindingExtensions::AddTrack(Restricted.Binding, UMovieSceneBoolTrack::StaticClass()));
				UMovieSceneBindingExtensions::RemoveTrack(Restricted.Binding, Restricted.Track);
				UMovieSceneBindingExtensions::Remove(Restricted.Binding);
			});
			TestEqual(TEXT("Write errors"), WriteErrors.Num(), 4);
			TestTrue(TEXT("Asset policy write diagnostic"), AllErrorsContain(WriteErrors, Diagnostic));
			const FMovieSceneBinding* StoredBinding = Restricted.Sequence->GetMovieScene()->FindBinding(Restricted.Binding.BindingID);
			if (TestNotNull(TEXT("Binding retained"), StoredBinding))
			{
				TestTrue(TEXT("Track retained"), StoredBinding->GetTracks().Contains(Restricted.Track));
			}
			TestFalse(TEXT("Denied writes leave package clean"), Restricted.Package->IsDirty());
		});
	}
	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("rejects hidden-asset reads and writes on the remaining binding accessors") : TEXT("allows read-only-asset reads but rejects writes on the remaining binding accessors"), [this, bHidden]()
		{
			using namespace UE::SequencerScripting::Tests;
			FBindingToolAssetFixture Restricted;
			UMovieScene* Scene = Restricted.Sequence->GetMovieScene();
			const FMovieSceneBindingProxy BoundTarget(Restricted.Binding);
			const FMovieSceneBindingProxy Other(Scene->AddPossessable(TEXT("Other"), AStaticMeshActor::StaticClass()), Restricted.Sequence.Get());
			const int32 OriginalSortingOrder = Scene->FindBinding(BoundTarget.BindingID)->GetSortingOrder();
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? IAssetTools::Get().GetFolderPermissionList()
				: IAssetTools::Get().GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
			Restricted.Package->SetDirtyFlag(false);
			const TCHAR* Diagnostic = bHidden ? TEXT("The owning asset is not visible in this editor") : TEXT("The owning asset is read-only in this editor");
			const TArray<TFunction<void()>> Reads = {
				[BoundTarget]() { UMovieSceneBindingExtensions::GetName(BoundTarget); },
				[BoundTarget]() { UMovieSceneBindingExtensions::GetSortingOrder(BoundTarget); },
				[BoundTarget]() { UMovieSceneBindingExtensions::GetParent(BoundTarget); },
				[BoundTarget]() { UMovieSceneBindingExtensions::GetPossessedObjectClass(BoundTarget); },
				[BoundTarget]() { UMovieSceneBindingExtensions::FindTracksByExactType(BoundTarget, UMovieSceneBoolTrack::StaticClass()); },
			};
			const TArray<TFunction<void()>> Writes = {
				[BoundTarget]() { UMovieSceneBindingExtensions::SetName(BoundTarget, TEXT("Blocked")); },
				[BoundTarget]() { UMovieSceneBindingExtensions::SetSortingOrder(BoundTarget, 7); },
				[BoundTarget, Other]() { UMovieSceneBindingExtensions::SetParent(BoundTarget, Other); },
				[BoundTarget, Other]() { UMovieSceneBindingExtensions::MoveBindingContents(BoundTarget, Other); },
				[Other, BoundTarget]() { UMovieSceneBindingExtensions::MoveBindingContents(Other, BoundTarget); },
				[BoundTarget]() { UMovieSceneBindingExtensions::SetSpawnableBindingID(BoundTarget, FMovieSceneObjectBindingID()); },
			};
			const TArray<FString> ReadErrors = CaptureScriptErrors([&Reads]()
			{
				for (const TFunction<void()>& Read : Reads)
				{
					Read();
				}
			});
			TestEqual(TEXT("Read errors"), ReadErrors.Num(), bHidden ? Reads.Num() : 0);
			TestTrue(TEXT("Read diagnostic"), AllErrorsContain(ReadErrors, Diagnostic));
			const TArray<FString> WriteErrors = CaptureScriptErrors([&Writes]()
			{
				for (const TFunction<void()>& Write : Writes)
				{
					Write();
				}
			});
			TestEqual(TEXT("Write errors"), WriteErrors.Num(), Writes.Num());
			TestTrue(TEXT("Write diagnostic"), AllErrorsContain(WriteErrors, Diagnostic));
			if (!bHidden)
			{
				TestEqual(TEXT("Read-only name readable"), UMovieSceneBindingExtensions::GetName(BoundTarget), FString(TEXT("Internal")));
				TestEqual(TEXT("Read-only sorting order readable"), UMovieSceneBindingExtensions::GetSortingOrder(BoundTarget), OriginalSortingOrder);
				TestFalse(TEXT("Read-only parent readable"), UMovieSceneBindingExtensions::GetParent(BoundTarget).BindingID.IsValid());
				TestEqual(TEXT("Read-only possessed class readable"), UMovieSceneBindingExtensions::GetPossessedObjectClass(BoundTarget), AStaticMeshActor::StaticClass());
				const TArray<UMovieSceneTrack*> ExactTracks = UMovieSceneBindingExtensions::FindTracksByExactType(BoundTarget, UMovieSceneBoolTrack::StaticClass());
				TestEqual(TEXT("Read-only exact track lookup"), ExactTracks.Num(), 1);
				TestTrue(TEXT("Read-only exact track identity"), ExactTracks.Contains(Restricted.Track));
			}
			TestEqual(TEXT("Name unchanged"), Scene->FindPossessable(BoundTarget.BindingID)->GetName(), FString(TEXT("Internal")));
			TestEqual(TEXT("Sorting order unchanged"), Scene->FindBinding(BoundTarget.BindingID)->GetSortingOrder(), OriginalSortingOrder);
			TestFalse(TEXT("Parent unchanged"), Scene->FindPossessable(BoundTarget.BindingID)->GetParent().IsValid());
			TestTrue(TEXT("Track retained"), Scene->FindBinding(BoundTarget.BindingID)->GetTracks().Contains(Restricted.Track));
			TestFalse(TEXT("Denied writes leave package clean"), Restricted.Package->IsDirty());
		});
	}

	It("applies names, sorting order, parenting, exact-type lookup and moved binding contents", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		const int32 OtherSortingOrder = UMovieSceneBindingExtensions::GetSortingOrder(OtherBinding);
		UMovieSceneBindingExtensions::SetName(Binding, TEXT("Renamed"));
		TestEqual(TEXT("Name read back"), UMovieSceneBindingExtensions::GetName(Binding), FString(TEXT("Renamed")));
		TestEqual(TEXT("Stored possessable name"), Scene->FindPossessable(Binding.BindingID)->GetName(), FString(TEXT("Renamed")));
		TestEqual(TEXT("Other binding name untouched"), UMovieSceneBindingExtensions::GetName(OtherBinding), FString(TEXT("Other")));
		UMovieSceneBindingExtensions::SetSortingOrder(Binding, 7);
		TestEqual(TEXT("Sorting order read back"), UMovieSceneBindingExtensions::GetSortingOrder(Binding), 7);
		TestEqual(TEXT("Other sorting order untouched"), UMovieSceneBindingExtensions::GetSortingOrder(OtherBinding), OtherSortingOrder);
		UMovieSceneBindingExtensions::SetParent(OtherBinding, Binding);
		TestEqual(TEXT("Parent read back"), UMovieSceneBindingExtensions::GetParent(OtherBinding).BindingID, Binding.BindingID);
		TestEqual(TEXT("Parent keeps the owning sequence"), UMovieSceneBindingExtensions::GetParent(OtherBinding).Sequence.Get(), static_cast<UMovieSceneSequence*>(Sequence.Get()));
		TestFalse(TEXT("Parent itself has no parent"), UMovieSceneBindingExtensions::GetParent(Binding).BindingID.IsValid());
		TestTrue(TEXT("Child listed under parent"), UMovieSceneBindingExtensions::GetChildPossessables(Binding).Contains(OtherBinding));
		TestEqual(TEXT("Possessed class"), UMovieSceneBindingExtensions::GetPossessedObjectClass(Binding), AStaticMeshActor::StaticClass());

		UMovieSceneTrack* BoolTrack = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneBoolTrack::StaticClass());
		UMovieSceneTrack* FloatTrack = UMovieSceneBindingExtensions::AddTrack(Binding, UMovieSceneFloatTrack::StaticClass());
		const TArray<UMovieSceneTrack*> ExactBool = UMovieSceneBindingExtensions::FindTracksByExactType(Binding, UMovieSceneBoolTrack::StaticClass());
		TestEqual(TEXT("Exact bool lookup count"), ExactBool.Num(), 1);
		TestTrue(TEXT("Exact bool lookup identity"), ExactBool.Contains(BoolTrack));
		TestTrue(TEXT("Abstract base is never an exact match"), UMovieSceneBindingExtensions::FindTracksByExactType(Binding, UMovieSceneTrack::StaticClass()).IsEmpty());
		const FMovieSceneBindingProxy Destination(Scene->AddPossessable(TEXT("Destination"), AStaticMeshActor::StaticClass()), Sequence.Get());
		BoolTrack->AddSection(*BoolTrack->CreateNewSection());
		FloatTrack->AddSection(*FloatTrack->CreateNewSection());
		UMovieSceneBindingExtensions::MoveBindingContents(Binding, Destination);
		const TArray<UMovieSceneTrack*> Moved = UMovieSceneBindingExtensions::GetTracks(Destination);
		TestEqual(TEXT("Both tracks moved"), Moved.Num(), 2);
		TestTrue(TEXT("Bool track moved"), Moved.Contains(BoolTrack));
		TestTrue(TEXT("Float track moved"), Moved.Contains(FloatTrack));
		TestEqual(TEXT("Moved bool track keeps its section"), BoolTrack->GetAllSections().Num(), 1);
		TestEqual(TEXT("Moved float track keeps its section"), FloatTrack->GetAllSections().Num(), 1);
		TestTrue(TEXT("Source emptied"), UMovieSceneBindingExtensions::GetTracks(Binding).IsEmpty());
		TestEqual(TEXT("Child re-parented to the destination"), UMovieSceneBindingExtensions::GetParent(OtherBinding).BindingID, Destination.BindingID);
	});

}

#endif // WITH_DEV_AUTOMATION_TESTS
