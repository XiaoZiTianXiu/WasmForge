// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneFolderExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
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
#include "Math/Color.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreMisc.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneFolder.h"
#include "ScopedTransaction.h"
#include "SequencerScriptingAccess.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "Templates/UnrealTemplate.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::SequencerScripting::Tests
{
	struct FFolderPermissionFixture
	{
		FFolderPermissionFixture()
			: AssetTools(FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get())
			, Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/FolderPermissions/%s"), *Owner.ToString()))
		{
			UPackage* Package = CreatePackage(*(FolderPath + TEXT("/Sequence")));
			Sequence.Reset(NewObject<ULevelSequence>(Package, "Sequence", RF_Public | RF_Standalone));
			Sequence->Initialize();
			Folder.Reset(NewObject<UMovieSceneFolder>(Sequence->GetMovieScene()));
			Sequence->GetMovieScene()->AddRootFolder(Folder.Get());
			Track.Reset(Sequence->GetMovieScene()->AddTrack<UMovieSceneBoolTrack>());
		}

		~FFolderPermissionFixture()
		{
			AssetTools.UnregisterIsObjectPathAllowedDelegate(Owner);
			AssetTools.GetFolderPermissionList()->UnregisterOwner(Owner);
			AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Sequence->GetOutermost()->SetDirtyFlag(false);
		}

		IAssetTools& AssetTools;
		FName Owner;
		FString FolderPath;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneFolder> Folder;
		TStrongObjectPtr<UMovieSceneBoolTrack> Track;
	};
}

BEGIN_DEFINE_SPEC(FMovieSceneFolderExtensionsSpec, "AI.Sequencer.MovieSceneFolderExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<UMovieSceneFolder> Folder;
	TStrongObjectPtr<UMovieSceneFolder> Child;
	TStrongObjectPtr<UMovieSceneBoolTrack> Track;
	FMovieSceneBindingProxy Binding;
	UMovieScene::FIsTrackClassAllowedEvent PreviousTrackClassFilter;
END_DEFINE_SPEC(FMovieSceneFolderExtensionsSpec)

void FMovieSceneFolderExtensionsSpec::Define()
{
	BeforeEach([this]()
	{
		PreviousTrackClassFilter = UMovieScene::IsTrackClassAllowedEvent;
		UMovieScene::IsTrackClassAllowedEvent.BindLambda([](UClass*)
		{
			return true;
		});
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		Folder.Reset(NewObject<UMovieSceneFolder>(MovieScene, NAME_None, RF_Transactional));
		Child.Reset(NewObject<UMovieSceneFolder>(MovieScene, NAME_None, RF_Transactional));
		MovieScene->AddRootFolder(Folder.Get());
		MovieScene->AddRootFolder(Child.Get());
		Track.Reset(MovieScene->AddTrack<UMovieSceneBoolTrack>());
		if (TestNotNull(TEXT("Fixture track"), Track.Get()))
		{
			Track->AddSection(*Track->CreateNewSection());
		}
		Binding = FMovieSceneBindingProxy(MovieScene->AddPossessable(TEXT("Bound object"), AStaticMeshActor::StaticClass()), Sequence.Get());
	});

	AfterEach([this]()
	{
		Binding = FMovieSceneBindingProxy();
		Track.Reset();
		Child.Reset();
		Folder.Reset();
		Sequence.Reset();
		UMovieScene::IsTrackClassAllowedEvent = PreviousTrackClassFilter;
	});

	It("exposes static tools with unchanged script flags, Python-only sorting orders and development-only colors", [this]()
	{
		UClass* LibraryClass = UMovieSceneFolderExtensions::StaticClass();
		TestTrue(TEXT("Provider interface"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));
		int32 Count = 0;
		for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			if (Function->HasMetaData("AICallable"))
			{
				++Count;
				const bool bGetter = Function->GetName().StartsWith(TEXT("Get"));
				const bool bPythonOnly = Function->GetName().EndsWith(TEXT("SortingOrder"));
				TestTrue(TEXT("Static"), Function->HasAnyFunctionFlags(FUNC_Static));
				TestEqual(TEXT("Blueprint callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable), !bPythonOnly);
				TestEqual(TEXT("Blueprint pure"), Function->HasAnyFunctionFlags(FUNC_BlueprintPure), bGetter && !bPythonOnly);
				TestEqual(TEXT("Python callable"), Function->HasMetaData("PythonCallable"), bPythonOnly);
				TestTrue(TEXT("Script method"), Function->HasMetaData("ScriptMethod"));
				TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"), bGetter ? FString(TEXT("Read")) : FString(TEXT("Write")));
				TestEqual(TEXT("Development-only metadata"), Function->HasMetaData("DevelopmentOnly"), Function->GetName().EndsWith(TEXT("Color")));
			}
		}
		TestEqual(TEXT("Tool count"), Count, 15);
	});

	It("roundtrips names, colors and sorting orders", [this]()
	{
		TestTrue(TEXT("Rename"), UMovieSceneFolderExtensions::SetFolderName(Folder.Get(), "Animation"));
		TestEqual(TEXT("Name"), UMovieSceneFolderExtensions::GetFolderName(Folder.Get()), FName("Animation"));
		TestTrue(TEXT("Set color"), UMovieSceneFolderExtensions::SetFolderColor(Folder.Get(), FColor(12, 34, 56, 255)));
		TestEqual(TEXT("Color"), UMovieSceneFolderExtensions::GetFolderColor(Folder.Get()), FColor(12, 34, 56, 255));
		TestEqual(TEXT("Default sorting order"), UMovieSceneFolderExtensions::GetSortingOrder(Folder.Get()), -1);
		UMovieSceneFolderExtensions::SetSortingOrder(Folder.Get(), 7);
		TestEqual(TEXT("Sorting order"), UMovieSceneFolderExtensions::GetSortingOrder(Folder.Get()), 7);
	});

	It("moves children from previous folders and removes them idempotently", [this]()
	{
		UMovieSceneFolder* Other = NewObject<UMovieSceneFolder>(Sequence->GetMovieScene());
		Sequence->GetMovieScene()->AddRootFolder(Other);
		TestTrue(TEXT("Initially empty folders"), UMovieSceneFolderExtensions::GetChildFolders(Folder.Get()).IsEmpty());
		TestTrue(TEXT("Initially empty tracks"), UMovieSceneFolderExtensions::GetChildTracks(Folder.Get()).IsEmpty());
		TestTrue(TEXT("Initially empty bindings"), UMovieSceneFolderExtensions::GetChildObjectBindings(Folder.Get()).IsEmpty());
		Other->AddChildFolder(Child.Get());
		Other->AddChildTrack(Track.Get());
		Other->AddChildObjectBinding(Binding.BindingID);
		TestTrue(TEXT("Add folder"), UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), Child.Get()));
		TestTrue(TEXT("Add track"), UMovieSceneFolderExtensions::AddChildTrack(Folder.Get(), Track.Get()));
		TestTrue(TEXT("Add binding"), UMovieSceneFolderExtensions::AddChildObjectBinding(Folder.Get(), Binding));
		TestTrue(TEXT("Child moved"), Other->GetChildFolders().IsEmpty());
		TestTrue(TEXT("Track moved"), Other->GetChildTracks().IsEmpty());
		TestTrue(TEXT("Binding moved"), Other->GetChildObjectBindings().IsEmpty());
		TestTrue(TEXT("Folder readback"), UMovieSceneFolderExtensions::GetChildFolders(Folder.Get()).Contains(Child.Get()));
		TestTrue(TEXT("Track readback"), UMovieSceneFolderExtensions::GetChildTracks(Folder.Get()).Contains(Track.Get()));
		const TArray<FMovieSceneBindingProxy> Bindings = UMovieSceneFolderExtensions::GetChildObjectBindings(Folder.Get());
		TestEqual(TEXT("Binding count"), Bindings.Num(), 1);
		TestTrue(TEXT("Binding preserves GUID and owning sequence"), Bindings.Contains(Binding));
		for (int32 Index = 0; Index < 2; ++Index)
		{
			TestTrue(TEXT("Remove folder"), UMovieSceneFolderExtensions::RemoveChildFolder(Folder.Get(), Child.Get()));
			TestTrue(TEXT("Remove track"), UMovieSceneFolderExtensions::RemoveChildTrack(Folder.Get(), Track.Get()));
			TestTrue(TEXT("Remove binding"), UMovieSceneFolderExtensions::RemoveChildObjectBinding(Folder.Get(), Binding));
		}
		TestTrue(TEXT("Folders removed"), Folder->GetChildFolders().IsEmpty());
		TestTrue(TEXT("Tracks removed"), Folder->GetChildTracks().IsEmpty());
		TestTrue(TEXT("Bindings removed"), Folder->GetChildObjectBindings().IsEmpty());
		TestEqual(TEXT("Folder membership does not touch the track's section"), Track->GetAllSections().Num(), 1);
		TestTrue(TEXT("Track stays a root track of its scene"), Sequence->GetMovieScene()->GetTracks().Contains(Track.Get()));
	});

	It("preserves GUID-only binding operations on generic folders", [this]()
	{
		const TStrongObjectPtr<UMovieSceneFolder> GenericFolder(NewObject<UMovieSceneFolder>());
		const TStrongObjectPtr<ULevelSequence> OtherSequence(NewObject<ULevelSequence>());
		for (UMovieSceneSequence* BindingSequence : { static_cast<UMovieSceneSequence*>(nullptr), static_cast<UMovieSceneSequence*>(OtherSequence.Get()) })
		{
			const FMovieSceneBindingProxy Proxy(Binding.BindingID, BindingSequence);
			TestTrue(TEXT("GUID accepted"), UMovieSceneFolderExtensions::AddChildObjectBinding(GenericFolder.Get(), Proxy));
			TestTrue(TEXT("GUID stored"), GenericFolder->GetChildObjectBindings().Contains(Binding.BindingID));
			TestTrue(TEXT("GUID removed"), UMovieSceneFolderExtensions::RemoveChildObjectBinding(GenericFolder.Get(), Proxy));
			TestTrue(TEXT("Empty after removal"), GenericFolder->GetChildObjectBindings().IsEmpty());
		}
	});

	const TArray<TPair<FString, TFunction<void()>>> NullCalls = {
		{ TEXT("GetFolderName"), []()
			{
				UMovieSceneFolderExtensions::GetFolderName(nullptr);
			} },
		{ TEXT("SetFolderName"), []()
			{
				UMovieSceneFolderExtensions::SetFolderName(nullptr, NAME_None);
			} },
		{ TEXT("GetFolderColor"), []()
			{
				UMovieSceneFolderExtensions::GetFolderColor(nullptr);
			} },
		{ TEXT("SetFolderColor"), []()
			{
				UMovieSceneFolderExtensions::SetFolderColor(nullptr, FColor::White);
			} },
		{ TEXT("GetSortingOrder"), []()
			{
				UMovieSceneFolderExtensions::GetSortingOrder(nullptr);
			} },
		{ TEXT("SetSortingOrder"), []()
			{
				UMovieSceneFolderExtensions::SetSortingOrder(nullptr, 0);
			} },
		{ TEXT("GetChildFolders"), []()
			{
				UMovieSceneFolderExtensions::GetChildFolders(nullptr);
			} },
		{ TEXT("AddChildFolder parent"), [this]()
			{
				UMovieSceneFolderExtensions::AddChildFolder(nullptr, Child.Get());
			} },
		{ TEXT("RemoveChildFolder parent"), [this]()
			{
				UMovieSceneFolderExtensions::RemoveChildFolder(nullptr, Child.Get());
			} },
		{ TEXT("AddChildFolder child"), [this]()
			{
				UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), nullptr);
			} },
		{ TEXT("RemoveChildFolder child"), [this]()
			{
				UMovieSceneFolderExtensions::RemoveChildFolder(Folder.Get(), nullptr);
			} },
		{ TEXT("GetChildTracks"), []()
			{
				UMovieSceneFolderExtensions::GetChildTracks(nullptr);
			} },
		{ TEXT("AddChildTrack folder"), [this]()
			{
				UMovieSceneFolderExtensions::AddChildTrack(nullptr, Track.Get());
			} },
		{ TEXT("RemoveChildTrack folder"), [this]()
			{
				UMovieSceneFolderExtensions::RemoveChildTrack(nullptr, Track.Get());
			} },
		{ TEXT("AddChildTrack track"), [this]()
			{
				UMovieSceneFolderExtensions::AddChildTrack(Folder.Get(), nullptr);
			} },
		{ TEXT("RemoveChildTrack track"), [this]()
			{
				UMovieSceneFolderExtensions::RemoveChildTrack(Folder.Get(), nullptr);
			} },
		{ TEXT("GetChildObjectBindings"), []()
			{
				UMovieSceneFolderExtensions::GetChildObjectBindings(nullptr);
			} },
		{ TEXT("AddChildObjectBinding"), [this]()
			{
				UMovieSceneFolderExtensions::AddChildObjectBinding(nullptr, Binding);
			} },
		{ TEXT("RemoveChildObjectBinding"), [this]()
			{
				UMovieSceneFolderExtensions::RemoveChildObjectBinding(nullptr, Binding);
			} }
	};
	for (const TPair<FString, TFunction<void()>>& NullCall : NullCalls)
	{
		It(NullCall.Key + TEXT(" raises on null input"), [this, Call = NullCall.Value]()
		{
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Call]()
			{
				Call();
			});
			TestTrue(TEXT("Null diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("null")));
		});
	}

	for (bool bAdd : { true, false })
	{
		It(bAdd ? TEXT("refuses invalid GUID additions without changing bindings") : TEXT("refuses invalid GUID removals without changing bindings"), [this, bAdd]()
		{
			Folder->AddChildObjectBinding(Binding.BindingID);
			bool bResult = true;
			UE::SequencerScripting::Tests::CaptureScriptErrors([this, bAdd, &bResult]()
			{
				bResult = bAdd
					? UMovieSceneFolderExtensions::AddChildObjectBinding(Folder.Get(), FMovieSceneBindingProxy())
					: UMovieSceneFolderExtensions::RemoveChildObjectBinding(Folder.Get(), FMovieSceneBindingProxy());
			});
			TestFalse(TEXT("Safe default"), bResult);
			TestTrue(TEXT("Existing binding unchanged"), Folder->GetChildObjectBindings().Contains(Binding.BindingID));
			TestEqual(TEXT("Binding count unchanged"), Folder->GetChildObjectBindings().Num(), 1);
		});
	}

	It("retains safe defaults and diagnostics without a script frame", [this]()
	{
		TestNull(TEXT("No script frame"), FFrame::GetThreadLocalTopStackFrame());
		int32 ErrorCount = 0;
		FScopedScriptExceptionHandler Handler([this, &ErrorCount](ELogVerbosity::Type Verbosity, const TCHAR* Message, const TCHAR*)
		{
			++ErrorCount;
			TestEqual(TEXT("Severity"), Verbosity, ELogVerbosity::Error);
			TestEqual(TEXT("Diagnostic"), FString(Message), FString(TEXT("Cannot call GetFolderName on a null folder")));
		});
		TestTrue(TEXT("Safe name"), UMovieSceneFolderExtensions::GetFolderName(nullptr).IsNone());
		TestEqual(TEXT("One native error"), ErrorCount, 1);
	});

	It("records folder changes in the caller's transaction", [this]()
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
		const FName OriginalName = Folder->GetFolderName();
		const FColor OriginalColor = Folder->GetFolderColor();
		const int32 OriginalSortingOrder = Folder->GetSortingOrder();
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneFolderExtensionsTests", "EditFolder", "Edit folder"));
			UMovieSceneFolderExtensions::SetFolderName(Folder.Get(), "Edited");
			UMovieSceneFolderExtensions::SetFolderColor(Folder.Get(), FColor::Red);
			UMovieSceneFolderExtensions::SetSortingOrder(Folder.Get(), 7);
			UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), Child.Get());
			UMovieSceneFolderExtensions::AddChildTrack(Folder.Get(), Track.Get());
			UMovieSceneFolderExtensions::AddChildObjectBinding(Folder.Get(), Binding);
		}
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Name restored"), Folder->GetFolderName(), OriginalName);
		TestEqual(TEXT("Color restored"), Folder->GetFolderColor(), OriginalColor);
		TestEqual(TEXT("Sorting order restored"), Folder->GetSortingOrder(), OriginalSortingOrder);
		TestTrue(TEXT("Folder addition undone"), Folder->GetChildFolders().IsEmpty());
		TestTrue(TEXT("Track addition undone"), Folder->GetChildTracks().IsEmpty());
		TestTrue(TEXT("Binding addition undone"), Folder->GetChildObjectBindings().IsEmpty());
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestEqual(TEXT("Name redone"), Folder->GetFolderName(), FName("Edited"));
		TestEqual(TEXT("Color redone"), Folder->GetFolderColor(), FColor::Red);
		TestEqual(TEXT("Sorting order redone"), Folder->GetSortingOrder(), 7);
		TestTrue(TEXT("Folder addition redone"), Folder->GetChildFolders().Contains(Child.Get()));
		TestTrue(TEXT("Track addition redone"), Folder->GetChildTracks().Contains(Track.Get()));
		TestTrue(TEXT("Binding addition redone"), Folder->GetChildObjectBindings().Contains(Binding.BindingID));
	});

	const TArray<TFunction<void(UMovieSceneFolder*)>> ReadCalls = {
		[](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::GetFolderName(Target);
		},
		[](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::GetFolderColor(Target);
		},
		[](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::GetSortingOrder(Target);
		},
		[](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::GetChildFolders(Target);
		},
		[](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::GetChildTracks(Target);
		},
		[](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::GetChildObjectBindings(Target);
		}
	};
	const TArray<TFunction<void(UMovieSceneFolder*)>> WriteCalls = {
		[](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::SetFolderName(Target, "Blocked");
		},
		[](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::SetFolderColor(Target, FColor::Red);
		},
		[](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::SetSortingOrder(Target, 7);
		},
		[this](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::AddChildFolder(Target, Child.Get());
		},
		[this](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::RemoveChildFolder(Target, Child.Get());
		},
		[this](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::AddChildTrack(Target, Track.Get());
		},
		[this](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::RemoveChildTrack(Target, Track.Get());
		},
		[this](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::AddChildObjectBinding(Target, Binding);
		},
		[this](UMovieSceneFolder* Target)
		{
			UMovieSceneFolderExtensions::RemoveChildObjectBinding(Target, Binding);
		}
	};
	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("rejects all operations on hidden assets") : TEXT("allows reading but rejects writing read-only assets"), [this, bHidden, ReadCalls, WriteCalls]()
		{
			UE::SequencerScripting::Tests::FFolderPermissionFixture Restricted;
			Restricted.Folder->SetFolderName("Original");
			const FColor OriginalColor = Restricted.Folder->GetFolderColor();
			const int32 OriginalSortingOrder = Restricted.Folder->GetSortingOrder();
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? Restricted.AssetTools.GetFolderPermissionList()
				: Restricted.AssetTools.GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
			using namespace UE::SequencerScripting::Tests;
			const TCHAR* Diagnostic = bHidden ? TEXT("The owning asset is not visible in this editor") : TEXT("The owning asset is read-only in this editor");
			for (const TFunction<void(UMovieSceneFolder*)>& Read : ReadCalls)
			{
				const TArray<FString> ReadErrors = CaptureScriptErrors([&Read, &Restricted]()
				{
					Read(Restricted.Folder.Get());
				});
				if (bHidden)
				{
					TestTrue(TEXT("Read permission"), IsSingleError(ReadErrors, Diagnostic));
				}
				else
				{
					TestEqual(TEXT("Read permission"), ReadErrors.Num(), 0);
				}
			}
			for (const TFunction<void(UMovieSceneFolder*)>& Write : WriteCalls)
			{
				const TArray<FString> WriteErrors = CaptureScriptErrors([&Write, &Restricted]()
				{
					Write(Restricted.Folder.Get());
				});
				TestTrue(TEXT("Write denied"), IsSingleError(WriteErrors, Diagnostic));
			}
			if (!bHidden)
			{
				TestEqual(TEXT("Read-only name readable"), UMovieSceneFolderExtensions::GetFolderName(Restricted.Folder.Get()), FName("Original"));
				TestEqual(TEXT("Read-only color readable"), UMovieSceneFolderExtensions::GetFolderColor(Restricted.Folder.Get()), OriginalColor);
				TestEqual(TEXT("Read-only sorting order readable"), UMovieSceneFolderExtensions::GetSortingOrder(Restricted.Folder.Get()), OriginalSortingOrder);
				TestTrue(TEXT("Read-only children readable"), UMovieSceneFolderExtensions::GetChildFolders(Restricted.Folder.Get()).IsEmpty());
			}
			TestEqual(TEXT("Name unchanged"), Restricted.Folder->GetFolderName(), FName("Original"));
			TestEqual(TEXT("Color unchanged"), Restricted.Folder->GetFolderColor(), OriginalColor);
			TestEqual(TEXT("Sorting order unchanged"), Restricted.Folder->GetSortingOrder(), OriginalSortingOrder);
			TestTrue(TEXT("Folders unchanged"), Restricted.Folder->GetChildFolders().IsEmpty());
			TestTrue(TEXT("Tracks unchanged"), Restricted.Folder->GetChildTracks().IsEmpty());
			TestTrue(TEXT("Bindings unchanged"), Restricted.Folder->GetChildObjectBindings().IsEmpty());
		});
	}

	It("enforces the owning asset object-path policy on reads and writes", [this]()
	{
		UE::SequencerScripting::Tests::FFolderPermissionFixture Restricted;
		const FString AssetPath = Restricted.Sequence->GetPathName();
		bool bAllowPath = true;
		int32 CheckedPathCount = 0;
		Restricted.AssetTools.RegisterIsObjectPathAllowedDelegate(Restricted.Owner,
			FIsObjectPathAllowed::CreateLambda([&](const FString& FullPathWithName, FText*)
			{
				if (FullPathWithName == AssetPath)
				{
					++CheckedPathCount;
					return bAllowPath;
				}
				return true;
			}));

		UE::SequencerScripting::InvalidateAssetAccessCache();
		const TArray<FString> AllowedErrors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
		{
			TestTrue(TEXT("Allowed path permits write"), UMovieSceneFolderExtensions::SetFolderName(Restricted.Folder.Get(), FName("Allowed")));
			TestEqual(TEXT("Allowed path permits read"), UMovieSceneFolderExtensions::GetFolderName(Restricted.Folder.Get()), FName("Allowed"));
		});
		TestEqual(TEXT("Allowed path raises nothing"), AllowedErrors.Num(), 0);
		TestTrue(TEXT("Canonical path delegate consulted"), CheckedPathCount >= 2);

		bAllowPath = false;
		UE::SequencerScripting::InvalidateAssetAccessCache();
		const TArray<FString> DeniedErrors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
		{
			TestTrue(TEXT("Denied path hides read"), UMovieSceneFolderExtensions::GetFolderName(Restricted.Folder.Get()).IsNone());
			TestFalse(TEXT("Denied path refuses write"), UMovieSceneFolderExtensions::SetFolderName(Restricted.Folder.Get(), FName("Denied")));
		});
		TestEqual(TEXT("Read and write report path denial"), DeniedErrors.Num(), 2);
		TestTrue(TEXT("Path policy diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(DeniedErrors, TEXT("The owning asset path is not allowed in this editor")));
		TestEqual(TEXT("Denied write leaves name unchanged"), Restricted.Folder->GetFolderName(), FName("Allowed"));

		bAllowPath = true;
		UE::SequencerScripting::InvalidateAssetAccessCache();
		TestEqual(TEXT("Restored path permits read"), UMovieSceneFolderExtensions::GetFolderName(Restricted.Folder.Get()), FName("Allowed"));
		Restricted.AssetTools.UnregisterIsObjectPathAllowedDelegate(Restricted.Owner);
	});

	It("rejects existing cycles before traversing folders for additions", [this]()
	{
		Folder->AddChildFolder(Folder.Get());
		Sequence->GetMovieScene()->AddRootFolder(Folder.Get());
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			TestFalse(TEXT("Folder addition rejected"), UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), Child.Get()));
			TestFalse(TEXT("Track addition rejected"), UMovieSceneFolderExtensions::AddChildTrack(Folder.Get(), Track.Get()));
			TestFalse(TEXT("Binding addition rejected"), UMovieSceneFolderExtensions::AddChildObjectBinding(Folder.Get(), Binding));
		});
		TestEqual(TEXT("Three cycle errors"), Errors.Num(), 3);
		TestTrue(TEXT("Existing cycle diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("Cannot modify a folder hierarchy containing a cycle")));
		TestEqual(TEXT("Existing children unchanged"), Folder->GetChildFolders().Num(), 1);
		TestTrue(TEXT("Tracks unchanged"), Folder->GetChildTracks().IsEmpty());
		TestTrue(TEXT("Bindings unchanged"), Folder->GetChildObjectBindings().IsEmpty());
	});

	It("allows shared descendants that do not form a cycle", [this]()
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		const TStrongObjectPtr<UMovieSceneFolder> First(NewObject<UMovieSceneFolder>(MovieScene));
		const TStrongObjectPtr<UMovieSceneFolder> Second(NewObject<UMovieSceneFolder>(MovieScene));
		const TStrongObjectPtr<UMovieSceneFolder> Shared(NewObject<UMovieSceneFolder>(MovieScene));
		First->AddChildFolder(Shared.Get());
		Second->AddChildFolder(Shared.Get());
		TestTrue(TEXT("First parent added"), UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), First.Get()));
		TestTrue(TEXT("Second parent added"), UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), Second.Get()));
		TestTrue(TEXT("Shared descendant traversal succeeds"), UMovieSceneFolderExtensions::AddChildTrack(Folder.Get(), Track.Get()));
		TestTrue(TEXT("Track added"), Folder->GetChildTracks().Contains(Track.Get()));
		TestEqual(TEXT("Both parents added"), Folder->GetChildFolders().Num(), 2);
		TestTrue(TEXT("First parent is a child"), Folder->GetChildFolders().Contains(First.Get()));
		TestTrue(TEXT("Second parent is a child"), Folder->GetChildFolders().Contains(Second.Get()));
		TestTrue(TEXT("Shared descendant kept under both parents"), First->GetChildFolders().Contains(Shared.Get()) && Second->GetChildFolders().Contains(Shared.Get()));
	});

	It("preflights all parents modified by additions before changing a folder", [this]()
	{
		UE::SequencerScripting::Tests::FFolderPermissionFixture Restricted;
		Folder->AddChildFolder(Restricted.Folder.Get());
		Restricted.AssetTools.GetWritableFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		Restricted.Sequence->GetOutermost()->SetDirtyFlag(false);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			TestFalse(TEXT("Folder addition rejected"), UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), Child.Get()));
			TestFalse(TEXT("Track addition rejected"), UMovieSceneFolderExtensions::AddChildTrack(Folder.Get(), Track.Get()));
			TestFalse(TEXT("Binding addition rejected"), UMovieSceneFolderExtensions::AddChildObjectBinding(Folder.Get(), Binding));
		});
		TestEqual(TEXT("Three write errors"), Errors.Num(), 3);
		TestTrue(TEXT("Read-only parent diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("The owning asset is read-only in this editor")));
		TestFalse(TEXT("Foreign package remains clean"), Restricted.Sequence->GetOutermost()->IsDirty());
		TestEqual(TEXT("Existing folder count unchanged"), Folder->GetChildFolders().Num(), 1);
		TestTrue(TEXT("Existing folder retained"), Folder->GetChildFolders().Contains(Restricted.Folder.Get()));
		TestTrue(TEXT("New child remains at root"), Sequence->GetMovieScene()->GetRootFolders().Contains(Child.Get()));
		TestTrue(TEXT("Tracks unchanged"), Folder->GetChildTracks().IsEmpty());
		TestTrue(TEXT("Bindings unchanged"), Folder->GetChildObjectBindings().IsEmpty());
	});

	It("rejects a track or folder owned by a read-only package but still references its binding sequence", [this]()
	{
		UE::SequencerScripting::Tests::FFolderPermissionFixture Restricted;
		Restricted.AssetTools.GetWritableFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		Restricted.Sequence->GetOutermost()->SetDirtyFlag(false);
		const FMovieSceneBindingProxy ReadOnlyBinding(Binding.BindingID, Restricted.Sequence.Get());
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
		{
			TestFalse(TEXT("Foreign track rejected"), UMovieSceneFolderExtensions::AddChildTrack(Folder.Get(), Restricted.Track.Get()));
			TestFalse(TEXT("Foreign folder rejected"), UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), Restricted.Folder.Get()));
		});
		TestTrue(TEXT("Read-only binding sequence referenced"), UMovieSceneFolderExtensions::AddChildObjectBinding(Folder.Get(), ReadOnlyBinding));
		TestEqual(TEXT("One ownership error per foreign child"), Errors.Num(), 2);
		if (Errors.Num() == 2)
		{
			TestTrue(TEXT("Track ownership diagnostic"), Errors[0].Contains(TEXT("Cannot add a track owned by a different movie scene")));
			TestTrue(TEXT("Folder ownership diagnostic"), Errors[1].Contains(TEXT("Cannot add a folder owned by a different movie scene")));
		}
		TestTrue(TEXT("Track not added"), Folder->GetChildTracks().IsEmpty());
		TestTrue(TEXT("Folder not added"), Folder->GetChildFolders().IsEmpty());
		TestTrue(TEXT("Binding retained"), Folder->GetChildObjectBindings().Contains(Binding.BindingID));
		TestFalse(TEXT("Referenced package remains clean"), Restricted.Sequence->GetOutermost()->IsDirty());
	});

	It("rejects a track or folder owned by another movie scene without changing either scene", [this]()
	{
		const TStrongObjectPtr<ULevelSequence> OtherSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		OtherSequence->Initialize();
		UMovieScene* OtherScene = OtherSequence->GetMovieScene();
		UMovieSceneFolder* OtherFolder = NewObject<UMovieSceneFolder>(OtherScene, NAME_None, RF_Transactional);
		OtherScene->AddRootFolder(OtherFolder);
		UMovieSceneTrack* OtherTrack = OtherScene->AddTrack<UMovieSceneBoolTrack>();
		OtherFolder->AddChildTrack(OtherTrack);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
		{
			TestFalse(TEXT("Foreign track rejected"), UMovieSceneFolderExtensions::AddChildTrack(Folder.Get(), OtherTrack));
			TestFalse(TEXT("Foreign folder rejected"), UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), OtherFolder));
		});
		TestEqual(TEXT("One ownership error per foreign child"), Errors.Num(), 2);
		TestTrue(TEXT("Ownership diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("owned by a different movie scene")));
		TestTrue(TEXT("Target folder tracks unchanged"), Folder->GetChildTracks().IsEmpty());
		TestTrue(TEXT("Target folder children unchanged"), Folder->GetChildFolders().IsEmpty());
		TestTrue(TEXT("Foreign track stays in its folder"), OtherFolder->GetChildTracks().Contains(OtherTrack));
		TestTrue(TEXT("Foreign folder stays a root folder"), OtherScene->GetRootFolders().Contains(OtherFolder));
	});

	It("rejects hidden children and binding sequence references before changing a visible folder", [this]()
	{
		UE::SequencerScripting::Tests::FFolderPermissionFixture Restricted;
		Folder->AddChildFolder(Restricted.Folder.Get());
		Folder->AddChildTrack(Restricted.Track.Get());
		Restricted.AssetTools.GetFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		const FMovieSceneBindingProxy HiddenBinding(Binding.BindingID, Restricted.Sequence.Get());
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
		{
			TestTrue(TEXT("Hidden folders not returned"), UMovieSceneFolderExtensions::GetChildFolders(Folder.Get()).IsEmpty());
			TestTrue(TEXT("Hidden tracks not returned"), UMovieSceneFolderExtensions::GetChildTracks(Folder.Get()).IsEmpty());
			TestFalse(TEXT("Hidden folder not added"), UMovieSceneFolderExtensions::AddChildFolder(Folder.Get(), Restricted.Folder.Get()));
			TestFalse(TEXT("Hidden folder not removed"), UMovieSceneFolderExtensions::RemoveChildFolder(Folder.Get(), Restricted.Folder.Get()));
			TestFalse(TEXT("Hidden track not added"), UMovieSceneFolderExtensions::AddChildTrack(Folder.Get(), Restricted.Track.Get()));
			TestFalse(TEXT("Hidden track not removed"), UMovieSceneFolderExtensions::RemoveChildTrack(Folder.Get(), Restricted.Track.Get()));
			TestFalse(TEXT("Hidden sequence not added"), UMovieSceneFolderExtensions::AddChildObjectBinding(Folder.Get(), HiddenBinding));
			TestFalse(TEXT("Hidden sequence not removed"), UMovieSceneFolderExtensions::RemoveChildObjectBinding(Folder.Get(), HiddenBinding));
		});
		TestEqual(TEXT("Eight visibility errors"), Errors.Num(), 8);
		TestTrue(TEXT("Visibility diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("The owning asset is not visible in this editor")));
		TestEqual(TEXT("Folder references unchanged"), Folder->GetChildFolders().Num(), 1);
		TestEqual(TEXT("Track references unchanged"), Folder->GetChildTracks().Num(), 1);
		TestTrue(TEXT("Bindings unchanged"), Folder->GetChildObjectBindings().IsEmpty());
	});
}

#endif
