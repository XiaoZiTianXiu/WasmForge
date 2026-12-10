// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneBindingTagExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Editor.h"
#include "Engine/StaticMeshActor.h"
#include "Editor/TransBuffer.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreMisc.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieSceneSequenceID.h"
#include "ScopedTransaction.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "ToolsetCore/ToolsetProvider.h"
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
	struct FBindingTagAssetFixture
	{
		FBindingTagAssetFixture()
			: Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/BindingTagPermissions/%s"), *Owner.ToString()))
		{
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), "Sequence", RF_Public | RF_Standalone));
			Sequence->Initialize();
			Binding = FMovieSceneBindingProxy(Sequence->GetMovieScene()->AddPossessable(TEXT("Bound object"), AStaticMeshActor::StaticClass()), Sequence.Get());
		}

		~FBindingTagAssetFixture()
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
	};
}

BEGIN_DEFINE_SPEC(FMovieSceneBindingTagExtensionsSpec, "AI.Sequencer.MovieSceneBindingTagExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	FMovieSceneBindingProxy Binding;
	FMovieSceneBindingProxy OtherBinding;
END_DEFINE_SPEC(FMovieSceneBindingTagExtensionsSpec)

void FMovieSceneBindingTagExtensionsSpec::Define()
{
	BeforeEach([this]()
	{
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		Binding = FMovieSceneBindingProxy(Sequence->GetMovieScene()->AddPossessable(TEXT("First"), AStaticMeshActor::StaticClass()), Sequence.Get());
		OtherBinding = FMovieSceneBindingProxy(Sequence->GetMovieScene()->AddPossessable(TEXT("Second"), AStaticMeshActor::StaticClass()), Sequence.Get());
	});

	AfterEach([this]()
	{
		Binding = FMovieSceneBindingProxy();
		OtherBinding = FMovieSceneBindingProxy();
		Sequence.Reset();
	});

	It("exposes five static tools with existing Blueprint and Python bindings", [this]()
	{
		UClass* LibraryClass = UMovieSceneBindingTagExtensions::StaticClass();
		TestTrue(TEXT("Provider interface"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));
		int32 ToolCount = 0;
		for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			if (Function->HasMetaData("AICallable"))
			{
				++ToolCount;
				const bool bRead = Function->GetName().StartsWith(TEXT("Get"));
				TestTrue(TEXT("Static dispatch"), Function->HasAnyFunctionFlags(FUNC_Static));
				TestTrue(TEXT("Blueprint callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
				TestEqual(TEXT("Blueprint pure"), Function->HasAnyFunctionFlags(FUNC_BlueprintPure), bRead);
				TestTrue(TEXT("Python extension method"), Function->HasMetaData("ScriptMethod"));
				TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"), bRead ? FString(TEXT("Read")) : FString(TEXT("Write")));
			}
		}
		TestEqual(TEXT("Tool count"), ToolCount, 5);
	});

	It("reads registered tags including unused ones and distinguishes root from nested binding IDs", [this]()
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		MovieScene->AddNewBindingTag("Unused");
		MovieScene->TagBinding("Nested", UE::MovieScene::FFixedObjectBindingID(Binding.BindingID, FMovieSceneSequenceID(17)));
		UMovieSceneBindingTagExtensions::TagBinding(Binding, "Root");
		const TArray<FName> AllTags = UMovieSceneBindingTagExtensions::GetAllBindingTags(Sequence.Get());
		TestEqual(TEXT("Registered tag count"), AllTags.Num(), 3);
		TestTrue(TEXT("Unused tag listed"), AllTags.Contains("Unused"));
		TestTrue(TEXT("Nested tag listed"), AllTags.Contains("Nested"));
		TestTrue(TEXT("Root tag listed"), AllTags.Contains("Root"));
		const TArray<FName> BindingTags = UMovieSceneBindingTagExtensions::GetBindingTags(Binding);
		TestEqual(TEXT("Only root binding tag returned"), BindingTags.Num(), 1);
		TestTrue(TEXT("Root association"), BindingTags.Contains("Root"));
	});

	It("removes one association then unregisters the tag across bindings", [this]()
	{
		UMovieSceneBindingTagExtensions::TagBinding(Binding, "Shared");
		UMovieSceneBindingTagExtensions::TagBinding(OtherBinding, "Shared");
		UMovieSceneBindingTagExtensions::TagBinding(Binding, "Shared");
		TestEqual(TEXT("Duplicate association avoided"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).Num(), 1);
		UMovieSceneBindingTagExtensions::UntagBinding(Binding, "Shared");
		TestTrue(TEXT("First association removed"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).IsEmpty());
		TestTrue(TEXT("Other association retained"), UMovieSceneBindingTagExtensions::GetBindingTags(OtherBinding).Contains("Shared"));
		TestTrue(TEXT("Registered while still used"), UMovieSceneBindingTagExtensions::GetAllBindingTags(Sequence.Get()).Contains("Shared"));
		UMovieSceneBindingTagExtensions::UntagBinding(Binding, "Absent");
		UMovieSceneBindingTagExtensions::UntagBinding(OtherBinding, "Shared");
		TestFalse(TEXT("Last association removes registration"), UMovieSceneBindingTagExtensions::GetAllBindingTags(Sequence.Get()).Contains("Shared"));
		UMovieSceneBindingTagExtensions::TagBinding(Binding, "Global");
		UMovieSceneBindingTagExtensions::TagBinding(OtherBinding, "Global");
		UMovieSceneBindingTagExtensions::RemoveBindingTag(Sequence.Get(), "Global");
		TestTrue(TEXT("First global association cleared"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).IsEmpty());
		TestTrue(TEXT("Second global association cleared"), UMovieSceneBindingTagExtensions::GetBindingTags(OtherBinding).IsEmpty());
		TestFalse(TEXT("Global tag unregistered"), UMovieSceneBindingTagExtensions::GetAllBindingTags(Sequence.Get()).Contains("Global"));
	});

	It("reports null sequences, invalid binding GUIDs, and empty names without mutations", [this]()
	{
		const FMovieSceneBindingProxy InvalidBinding(FGuid(), Sequence.Get());
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
		{
			TestTrue(TEXT("Null sequence result"), UMovieSceneBindingTagExtensions::GetAllBindingTags(nullptr).IsEmpty());
			TestTrue(TEXT("Null binding sequence result"), UMovieSceneBindingTagExtensions::GetBindingTags(FMovieSceneBindingProxy()).IsEmpty());
			TestTrue(TEXT("Invalid GUID result"), UMovieSceneBindingTagExtensions::GetBindingTags(InvalidBinding).IsEmpty());
			UMovieSceneBindingTagExtensions::TagBinding(InvalidBinding, "Invalid");
			UMovieSceneBindingTagExtensions::UntagBinding(InvalidBinding, "Invalid");
			UMovieSceneBindingTagExtensions::TagBinding(Binding, NAME_None);
			UMovieSceneBindingTagExtensions::UntagBinding(Binding, NAME_None);
			UMovieSceneBindingTagExtensions::RemoveBindingTag(Sequence.Get(), NAME_None);
			UMovieSceneBindingTagExtensions::RemoveBindingTag(nullptr, "Invalid");
		});
		TestEqual(TEXT("One structured error per invalid call"), Errors.Num(), 9);
		if (Errors.Num() == 9)
		{
			const TCHAR* Expected[] =
			{
				TEXT("Cannot access binding tags on a null sequence"),
				TEXT("Cannot access binding tags on a null sequence"),
				TEXT("Cannot access binding tags with an invalid binding GUID"),
				TEXT("Cannot access binding tags with an invalid binding GUID"),
				TEXT("Cannot access binding tags with an invalid binding GUID"),
				TEXT("Cannot use an empty binding tag name"),
				TEXT("Cannot use an empty binding tag name"),
				TEXT("Cannot use an empty binding tag name"),
				TEXT("Cannot access binding tags on a null sequence"),
			};
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Expected); ++Index)
			{
				TestTrue(FString::Printf(TEXT("Diagnostic %d"), Index), Errors[Index].Contains(Expected[Index]));
			}
		}
		TestTrue(TEXT("No tags created"), UMovieSceneBindingTagExtensions::GetAllBindingTags(Sequence.Get()).IsEmpty());
	});

	It("rejects tag writes on a read-only movie scene", [this]()
	{
		UMovieSceneBindingTagExtensions::TagBinding(Binding, "Original");
		Sequence->GetMovieScene()->SetReadOnly(true);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneBindingTagExtensions::TagBinding(Binding, "Blocked");
			UMovieSceneBindingTagExtensions::UntagBinding(Binding, "Original");
			UMovieSceneBindingTagExtensions::RemoveBindingTag(Sequence.Get(), "Original");
		});
		Sequence->GetMovieScene()->SetReadOnly(false);
		TestEqual(TEXT("One error per write"), Errors.Num(), 3);
		TestTrue(TEXT("Read-only scene diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("The owning movie scene is read-only")));
		TestTrue(TEXT("Existing tag retained"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).Contains("Original"));
		TestFalse(TEXT("New tag absent"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).Contains("Blocked"));
	});

	It("records tag mutations in the caller's transaction", [this]()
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
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneBindingTagExtensionsTests", "TagBinding", "Tag binding"));
			UMovieSceneBindingTagExtensions::TagBinding(Binding, "Undoable");
		}
		TestTrue(TEXT("Tag present"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).Contains("Undoable"));
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Tag undone"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).IsEmpty());
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestTrue(TEXT("Tag redone"), UMovieSceneBindingTagExtensions::GetBindingTags(Binding).Contains("Undoable"));
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("rejects reads and writes on hidden assets") : TEXT("reads but rejects writes on read-only assets"), [this, bHidden]()
		{
			UE::SequencerScripting::Tests::FBindingTagAssetFixture Restricted;
			UMovieSceneBindingTagExtensions::TagBinding(Restricted.Binding, "Original");
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? IAssetTools::Get().GetFolderPermissionList()
				: IAssetTools::Get().GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
			Restricted.Package->SetDirtyFlag(false);
			using namespace UE::SequencerScripting::Tests;
			const TCHAR* Diagnostic = bHidden ? TEXT("The owning asset is not visible in this editor") : TEXT("The owning asset is read-only in this editor");
			TArray<FName> AllTags;
			TArray<FName> BindingTags;
			const TArray<FString> ReadErrors = CaptureScriptErrors([&]()
			{
				AllTags = UMovieSceneBindingTagExtensions::GetAllBindingTags(Restricted.Sequence.Get());
				BindingTags = UMovieSceneBindingTagExtensions::GetBindingTags(Restricted.Binding);
			});
			TestEqual(TEXT("Read errors"), ReadErrors.Num(), bHidden ? 2 : 0);
			TestTrue(TEXT("Hidden read diagnostic"), AllErrorsContain(ReadErrors, Diagnostic));
			TestEqual(TEXT("Registered tags visibility"), AllTags.Contains("Original"), !bHidden);
			TestEqual(TEXT("Binding tags visibility"), BindingTags.Contains("Original"), !bHidden);
			const TArray<FString> WriteErrors = CaptureScriptErrors([&]()
			{
				UMovieSceneBindingTagExtensions::TagBinding(Restricted.Binding, "Blocked");
				UMovieSceneBindingTagExtensions::UntagBinding(Restricted.Binding, "Original");
				UMovieSceneBindingTagExtensions::RemoveBindingTag(Restricted.Sequence.Get(), "Original");
			});
			TestEqual(TEXT("Write errors"), WriteErrors.Num(), 3);
			TestTrue(TEXT("Asset policy write diagnostic"), AllErrorsContain(WriteErrors, Diagnostic));
			TestTrue(TEXT("Existing tag retained"), Restricted.Sequence->GetMovieScene()->AllTaggedBindings().Contains("Original"));
			TestFalse(TEXT("New tag absent"), Restricted.Sequence->GetMovieScene()->AllTaggedBindings().Contains("Blocked"));
			TestFalse(TEXT("Denied writes leave package clean"), Restricted.Package->IsDirty());
		});
	}
}

#endif
