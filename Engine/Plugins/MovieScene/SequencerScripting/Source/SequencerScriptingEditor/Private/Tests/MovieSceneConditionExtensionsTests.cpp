// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneConditionExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Conditions/MovieSceneCondition.h"
#include "Conditions/MovieScenePlatformCondition.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreMisc.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/SubclassOf.h"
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
	struct FConditionAssetFixture
	{
		FConditionAssetFixture()
			: Package(CreatePackage(*(TEXT("/Game/Automation/ConditionPermissions/") + FGuid::NewGuid().ToString())))
			, Sequence(NewObject<ULevelSequence>(Package.Get(), "ConditionSequence", RF_Public | RF_Standalone))
		{
			Sequence->Initialize();
		}

		~FConditionAssetFixture()
		{
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
	};

	struct FScopedConditionAssetDenial
	{
		FScopedConditionAssetDenial(TSharedRef<FPathPermissionList> InPermissions)
			: Permissions(MoveTemp(InPermissions))
			, Owner(*FGuid::NewGuid().ToString())
		{
			Permissions->AddDenyListItem(Owner, TEXT("/Game/Automation/ConditionPermissions"));
		}

		~FScopedConditionAssetDenial()
		{
			Permissions->UnregisterOwner(Owner);
		}

		TSharedRef<FPathPermissionList> Permissions;
		FName Owner;
	};
}

BEGIN_DEFINE_SPEC(FMovieSceneConditionExtensionsSpec, "AI.Sequencer.MovieSceneConditionExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<UMovieSceneBoolTrack> Track;
	TStrongObjectPtr<UMovieSceneBoolSection> Section;
	UMovieScene::FIsConditionClassAllowedEvent PreviousClassFilter;
END_DEFINE_SPEC(FMovieSceneConditionExtensionsSpec)

void FMovieSceneConditionExtensionsSpec::Define()
{
	BeforeEach([this]()
	{
		PreviousClassFilter = UMovieScene::IsConditionClassAllowedEvent;
		UMovieScene::IsConditionClassAllowedEvent.BindLambda([](const UClass*)
		{
			return true;
		});
		Track.Reset(NewObject<UMovieSceneBoolTrack>(GetTransientPackage(), NAME_None, RF_Transactional));
		Section.Reset(NewObject<UMovieSceneBoolSection>(Track.Get(), NAME_None, RF_Transactional));
	});

	AfterEach([this]()
	{
		Section.Reset();
		Track.Reset();
		UMovieScene::IsConditionClassAllowedEvent = PreviousClassFilter;
	});

	It("exposes exactly nine static tools while retaining Blueprint and Python binding flags", [this]()
	{
		UClass* LibraryClass = UMovieSceneConditionExtensions::StaticClass();
		TestTrue(TEXT("Provider interface"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));
		int32 ToolCount = 0;
		for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			if (Function->HasMetaData("AICallable"))
			{
				++ToolCount;
				TestTrue(TEXT("Static dispatch"), Function->HasAnyFunctionFlags(FUNC_Static));
				TestTrue(TEXT("Existing script exposure"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
				TestTrue(TEXT("Existing extension method"), Function->HasMetaData("ScriptMethod"));
				TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"),
					Function->GetName().StartsWith(TEXT("Get")) ? FString(TEXT("Read")) : FString(TEXT("Write")));
			}
		}
		TestEqual(TEXT("Tool count"), ToolCount, 9);
	});

	const TArray<FString> Targets = { TEXT("Section"), TEXT("Track"), TEXT("TrackRow") };
	for (const FString& Target : Targets)
	{
		Describe(Target, [this, Target]()
		{
			const TFunction<UMovieSceneCondition*()> GetCondition = [this, Target]()
			{
				if (Target == TEXT("Section"))
				{
					return UMovieSceneConditionExtensions::GetSectionCondition(Section.Get());
				}
				return Target == TEXT("Track")
					? UMovieSceneConditionExtensions::GetTrackCondition(Track.Get())
					: UMovieSceneConditionExtensions::GetTrackRowCondition(Track.Get(), 3);
			};
			const TFunction<void(TSubclassOf<UMovieSceneCondition>)> SetCondition = [this, Target](TSubclassOf<UMovieSceneCondition> ConditionClass)
			{
				if (Target == TEXT("Section"))
				{
					UMovieSceneConditionExtensions::SetSectionCondition(Section.Get(), ConditionClass);
				}
				else if (Target == TEXT("Track"))
				{
					UMovieSceneConditionExtensions::SetTrackCondition(Track.Get(), ConditionClass);
				}
				else
				{
					UMovieSceneConditionExtensions::SetTrackRowCondition(Track.Get(), 3, ConditionClass);
				}
			};
			const TFunction<void()> ClearCondition = [this, Target]()
			{
				if (Target == TEXT("Section"))
				{
					UMovieSceneConditionExtensions::ClearSectionCondition(Section.Get());
				}
				else if (Target == TEXT("Track"))
				{
					UMovieSceneConditionExtensions::ClearTrackCondition(Track.Get());
				}
				else
				{
					UMovieSceneConditionExtensions::ClearTrackRowCondition(Track.Get(), 3);
				}
			};

			It("creates owned condition objects, replaces them, and clears them", [this, Target, GetCondition, SetCondition, ClearCondition]()
			{
				TestNull(TEXT("Initially empty"), GetCondition());
				SetCondition(UMovieScenePlatformCondition::StaticClass());
				UMovieSceneCondition* FirstCondition = GetCondition();
				if (!TestNotNull(TEXT("Created condition"), FirstCondition))
				{
					return;
				}
				TestEqual(TEXT("Concrete class"), FirstCondition->GetClass(), UMovieScenePlatformCondition::StaticClass());
				TestEqual(TEXT("Owned by target"), FirstCondition->GetOuter(),
					Target == TEXT("Section") ? static_cast<UObject*>(Section.Get()) : static_cast<UObject*>(Track.Get()));
				SetCondition(UMovieScenePlatformCondition::StaticClass());
				TestNotEqual(TEXT("Replacement is a fresh object"), GetCondition(), FirstCondition);
				ClearCondition();
				TestNull(TEXT("Explicit clear"), GetCondition());
				SetCondition(UMovieScenePlatformCondition::StaticClass());
				SetCondition(nullptr);
				TestNull(TEXT("Null class clears"), GetCondition());
				ClearCondition();
				TestNull(TEXT("Clear is idempotent"), GetCondition());
			});

			It("rejects abstract classes without changing the existing condition", [this, GetCondition, SetCondition]()
			{
				SetCondition(UMovieScenePlatformCondition::StaticClass());
				UMovieSceneCondition* Previous = GetCondition();
				const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&SetCondition]()
				{
					SetCondition(UMovieSceneCondition::StaticClass());
				});
				TestTrue(TEXT("Abstract diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Condition class MovieSceneCondition is abstract")));
				TestEqual(TEXT("Condition unchanged"), GetCondition(), Previous);
			});

			It("rejects deprecated and superseded classes without changing the existing condition", [this, GetCondition, SetCondition]()
			{
				SetCondition(UMovieScenePlatformCondition::StaticClass());
				UMovieSceneCondition* Previous = GetCondition();
				UClass* ConditionClass = UMovieScenePlatformCondition::StaticClass();
				const EClassFlags OriginalFlags = ConditionClass->ClassFlags;
				ON_SCOPE_EXIT { ConditionClass->ClassFlags = OriginalFlags; };
				for (const EClassFlags InvalidFlag : { CLASS_Deprecated, CLASS_NewerVersionExists })
				{
					ConditionClass->ClassFlags = OriginalFlags | InvalidFlag;
					const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&SetCondition, ConditionClass]()
					{
						SetCondition(ConditionClass);
					});
					TestTrue(TEXT("Invalid class diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Condition class MovieScenePlatformCondition is deprecated or superseded")));
					TestEqual(TEXT("Condition unchanged"), GetCondition(), Previous);
				}
			});

			It("enforces editor class restrictions without changing the existing condition", [this, GetCondition, SetCondition]()
			{
				SetCondition(UMovieScenePlatformCondition::StaticClass());
				UMovieSceneCondition* Previous = GetCondition();
				UMovieScene::IsConditionClassAllowedEvent.BindLambda([](const UClass*)
				{
					return false;
				});
				const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&SetCondition]()
				{
					SetCondition(UMovieScenePlatformCondition::StaticClass());
				});
				TestTrue(TEXT("Restriction diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Condition class MovieScenePlatformCondition is not allowed in this editor")));
				TestEqual(TEXT("Condition unchanged"), GetCondition(), Previous);
				SetCondition(nullptr);
				TestNull(TEXT("Clearing remains allowed"), GetCondition());
			});

			It("records set and clear operations in the caller's transaction", [this, GetCondition, SetCondition, ClearCondition]()
			{
				if (!TestTrue(TEXT("No active editor transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
				{
					return;
				}

				// Never consume or replace the user's undo history with test transactions.
				const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
				const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
				TestBuffer->Initialize(1024 * 1024);
				TGuardValue<TObjectPtr<UTransactor>> TransactionBufferGuard(GEditor->Trans, TestBuffer.Get());

				{
					FScopedTransaction Transaction(NSLOCTEXT("MovieSceneConditionExtensionsTests", "SetCondition", "Set condition"));
					SetCondition(UMovieScenePlatformCondition::StaticClass());
				}
				UMovieSceneCondition* SetResult = GetCondition();
				if (TestNotNull(TEXT("Set condition"), SetResult))
				{
					TestEqual(TEXT("Set class"), SetResult->GetClass(), UMovieScenePlatformCondition::StaticClass());
				}
				TestTrue(TEXT("Undo set"), GEditor->UndoTransaction());
				TestNull(TEXT("Undone set"), GetCondition());
				TestTrue(TEXT("Redo set"), GEditor->RedoTransaction());
				UMovieSceneCondition* RedoneSet = GetCondition();
				if (TestNotNull(TEXT("Redone set"), RedoneSet))
				{
					TestEqual(TEXT("Redone class"), RedoneSet->GetClass(), UMovieScenePlatformCondition::StaticClass());
				}
				{
					FScopedTransaction Transaction(NSLOCTEXT("MovieSceneConditionExtensionsTests", "ClearCondition", "Clear condition"));
					ClearCondition();
				}
				TestNull(TEXT("Cleared condition"), GetCondition());
				TestTrue(TEXT("Undo clear"), GEditor->UndoTransaction());
				UMovieSceneCondition* UndoneClear = GetCondition();
				if (TestNotNull(TEXT("Undone clear"), UndoneClear))
				{
					TestEqual(TEXT("Restored class"), UndoneClear->GetClass(), UMovieScenePlatformCondition::StaticClass());
				}
				TestTrue(TEXT("Redo clear"), GEditor->RedoTransaction());
				TestNull(TEXT("Redone clear"), GetCondition());
			});

			It("denies hidden owning assets before reading or changing conditions", [this, GetCondition, SetCondition, ClearCondition]()
			{
				UE::SequencerScripting::Tests::FConditionAssetFixture Asset;
				Track.Reset(NewObject<UMovieSceneBoolTrack>(Asset.Sequence->GetMovieScene(), NAME_None, RF_Transactional));
				Section.Reset(NewObject<UMovieSceneBoolSection>(Track.Get(), NAME_None, RF_Transactional));
				SetCondition(UMovieScenePlatformCondition::StaticClass());
				UMovieSceneCondition* Previous = GetCondition();
				TestNotNull(TEXT("Initial condition"), Previous);
				Asset.Package->SetDirtyFlag(false);
				{
					UE::SequencerScripting::Tests::FScopedConditionAssetDenial Denial(IAssetTools::Get().GetFolderPermissionList());
					const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
					{
						TestNull(TEXT("Hidden condition is not returned"), GetCondition());
						SetCondition(UMovieScenePlatformCondition::StaticClass());
						ClearCondition();
					});
					TestEqual(TEXT("All operations denied"), Errors.Num(), 3);
					for (const FString& Error : Errors)
					{
						TestEqual(TEXT("Visibility diagnostic"), Error, TEXT("The owning asset is not visible in this editor"));
					}
					TestFalse(TEXT("No dirtying"), Asset.Package->IsDirty());
				}
				TestEqual(TEXT("Condition unchanged after restoring policy"), GetCondition(), Previous);
			});

			It("permits reads but denies writes to read-only owning assets", [this, GetCondition, SetCondition, ClearCondition]()
			{
				UE::SequencerScripting::Tests::FConditionAssetFixture Asset;
				Track.Reset(NewObject<UMovieSceneBoolTrack>(Asset.Sequence->GetMovieScene(), NAME_None, RF_Transactional));
				Section.Reset(NewObject<UMovieSceneBoolSection>(Track.Get(), NAME_None, RF_Transactional));
				SetCondition(UMovieScenePlatformCondition::StaticClass());
				UMovieSceneCondition* Previous = GetCondition();
				TestNotNull(TEXT("Initial condition"), Previous);
				Asset.Package->SetDirtyFlag(false);
				{
					UE::SequencerScripting::Tests::FScopedConditionAssetDenial Denial(IAssetTools::Get().GetWritableFolderPermissionList());
					const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
					{
						TestEqual(TEXT("Read remains allowed"), GetCondition(), Previous);
						SetCondition(UMovieScenePlatformCondition::StaticClass());
						SetCondition(nullptr);
						ClearCondition();
					});
					TestEqual(TEXT("All mutations denied"), Errors.Num(), 3);
					for (const FString& Error : Errors)
					{
						TestEqual(TEXT("Write diagnostic"), Error, TEXT("The owning asset is read-only in this editor"));
					}
					TestEqual(TEXT("Condition unchanged"), GetCondition(), Previous);
					TestFalse(TEXT("No dirtying"), Asset.Package->IsDirty());
				}
				ClearCondition();
				TestNull(TEXT("Write allowed after restoring policy"), GetCondition());
			});
		});
	}

	It("does not create row metadata when the owning asset is read-only", [this]()
	{
		UE::SequencerScripting::Tests::FConditionAssetFixture Asset;
		Track.Reset(NewObject<UMovieSceneBoolTrack>(Asset.Sequence->GetMovieScene(), NAME_None, RF_Transactional));
		Asset.Package->SetDirtyFlag(false);
		UE::SequencerScripting::Tests::FScopedConditionAssetDenial Denial(IAssetTools::Get().GetWritableFolderPermissionList());
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneConditionExtensions::SetTrackRowCondition(Track.Get(), 17, UMovieScenePlatformCondition::StaticClass());
			UMovieSceneConditionExtensions::SetTrackRowCondition(Track.Get(), 18, nullptr);
			UMovieSceneConditionExtensions::ClearTrackRowCondition(Track.Get(), 19);
		});
		TestEqual(TEXT("All writes denied"), Errors.Num(), 3);
		TestTrue(TEXT("Write diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("The owning asset is read-only in this editor")));
		TestNull(TEXT("Set did not add metadata"), Track->FindTrackRowMetadata(17));
		TestNull(TEXT("Null set did not add metadata"), Track->FindTrackRowMetadata(18));
		TestNull(TEXT("Clear did not add metadata"), Track->FindTrackRowMetadata(19));
		TestFalse(TEXT("No dirtying"), Asset.Package->IsDirty());
	});

	It("denies mutation of a cooked owning asset while preserving reads", [this]()
	{
		UE::SequencerScripting::Tests::FConditionAssetFixture Asset;
		Track.Reset(NewObject<UMovieSceneBoolTrack>(Asset.Sequence->GetMovieScene(), NAME_None, RF_Transactional));
		UMovieSceneConditionExtensions::SetTrackCondition(Track.Get(), UMovieScenePlatformCondition::StaticClass());
		UMovieSceneCondition* Previous = UMovieSceneConditionExtensions::GetTrackCondition(Track.Get());
		TestNotNull(TEXT("Initial condition"), Previous);
		Asset.Package->SetDirtyFlag(false);
		Asset.Package->SetPackageFlags(PKG_Cooked);
		ON_SCOPE_EXIT { Asset.Package->ClearPackageFlags(PKG_Cooked); };
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneConditionExtensions::ClearTrackCondition(Track.Get());
		});
		TestTrue(TEXT("Cooked write denied"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("The owning asset is read-only in this editor")));
		TestEqual(TEXT("Read remains allowed"), UMovieSceneConditionExtensions::GetTrackCondition(Track.Get()), Previous);
		TestFalse(TEXT("No dirtying"), Asset.Package->IsDirty());
	});

	const TArray<TPair<FString, TFunction<void()>>> NullCalls = {
		{ TEXT("GetSectionCondition"), []()
			{
				UMovieSceneConditionExtensions::GetSectionCondition(nullptr);
			} },
		{ TEXT("SetSectionCondition"), []()
			{
				UMovieSceneConditionExtensions::SetSectionCondition(nullptr, nullptr);
			} },
		{ TEXT("ClearSectionCondition"), []()
			{
				UMovieSceneConditionExtensions::ClearSectionCondition(nullptr);
			} },
		{ TEXT("GetTrackCondition"), []()
			{
				UMovieSceneConditionExtensions::GetTrackCondition(nullptr);
			} },
		{ TEXT("SetTrackCondition"), []()
			{
				UMovieSceneConditionExtensions::SetTrackCondition(nullptr, nullptr);
			} },
		{ TEXT("ClearTrackCondition"), []()
			{
				UMovieSceneConditionExtensions::ClearTrackCondition(nullptr);
			} },
		{ TEXT("GetTrackRowCondition"), []()
			{
				UMovieSceneConditionExtensions::GetTrackRowCondition(nullptr, 3);
			} },
		{ TEXT("SetTrackRowCondition"), []()
			{
				UMovieSceneConditionExtensions::SetTrackRowCondition(nullptr, 3, nullptr);
			} },
		{ TEXT("ClearTrackRowCondition"), []()
			{
				UMovieSceneConditionExtensions::ClearTrackRowCondition(nullptr, 3);
			} }
	};
	for (const TPair<FString, TFunction<void()>>& NullCall : NullCalls)
	{
		It(NullCall.Key + TEXT(" raises for a null target"), [this, Call = NullCall.Value]()
		{
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Call]()
			{
				Call();
			});
			TestTrue(TEXT("Null diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("null")));
		});
	}

	It("does not create metadata when reading or clearing an absent row", [this]()
	{
		TestNull(TEXT("Absent condition"), UMovieSceneConditionExtensions::GetTrackRowCondition(Track.Get(), 7));
		UMovieSceneConditionExtensions::ClearTrackRowCondition(Track.Get(), 7);
		TestNull(TEXT("Metadata remains absent"), Track->FindTrackRowMetadata(7));
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneConditionExtensions::SetTrackRowCondition(Track.Get(), 7, UMovieSceneCondition::StaticClass());
		});
		TestTrue(TEXT("Abstract class rejected"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Condition class MovieSceneCondition is abstract")));
		TestNull(TEXT("Rejected set leaves metadata absent"), Track->FindTrackRowMetadata(7));
	});

	It("rejects condition writes on locked sections and read-only movie scenes", [this]()
	{
		UMovieScene* Scene = NewObject<UMovieScene>(GetTransientPackage(), NAME_None, RF_Transactional);
		Track.Reset(NewObject<UMovieSceneBoolTrack>(Scene, NAME_None, RF_Transactional));
		Section.Reset(NewObject<UMovieSceneBoolSection>(Track.Get(), NAME_None, RF_Transactional));
		UMovieSceneConditionExtensions::SetSectionCondition(Section.Get(), UMovieScenePlatformCondition::StaticClass());
		UMovieSceneCondition* Previous = UMovieSceneConditionExtensions::GetSectionCondition(Section.Get());
		Section->SetIsLocked(true);
		const TArray<FString> LockedErrors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneConditionExtensions::ClearSectionCondition(Section.Get());
		});
		Section->SetIsLocked(false);
		TestTrue(TEXT("Locked section diagnostic"), UE::SequencerScripting::Tests::IsSingleError(LockedErrors, TEXT("The owning section is locked and read-only")));
		TestEqual(TEXT("Locked section condition unchanged"), UMovieSceneConditionExtensions::GetSectionCondition(Section.Get()), Previous);

		Scene->SetReadOnly(true);
		const TArray<FString> SceneErrors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneConditionExtensions::SetTrackCondition(Track.Get(), UMovieScenePlatformCondition::StaticClass());
		});
		Scene->SetReadOnly(false);
		TestTrue(TEXT("Read-only scene diagnostic"), UE::SequencerScripting::Tests::IsSingleError(SceneErrors, TEXT("The owning movie scene is read-only")));
		TestNull(TEXT("Read-only scene condition unchanged"), UMovieSceneConditionExtensions::GetTrackCondition(Track.Get()));
	});

	It("preserves independent row metadata and existing integer row keys", [this]()
	{
		UMovieSceneConditionExtensions::SetTrackRowCondition(Track.Get(), -1, UMovieScenePlatformCondition::StaticClass());
		UMovieSceneConditionExtensions::SetTrackRowCondition(Track.Get(), 3, UMovieScenePlatformCondition::StaticClass());
		UMovieSceneConditionExtensions::ClearTrackRowCondition(Track.Get(), 3);
		UMovieSceneCondition* OtherRow = UMovieSceneConditionExtensions::GetTrackRowCondition(Track.Get(), -1);
		if (TestNotNull(TEXT("Other row remains"), OtherRow))
		{
			TestEqual(TEXT("Other row class"), OtherRow->GetClass(), UMovieScenePlatformCondition::StaticClass());
		}
		TestNull(TEXT("Selected row cleared"), UMovieSceneConditionExtensions::GetTrackRowCondition(Track.Get(), 3));
		TestNull(TEXT("Track-level condition untouched by row edits"), UMovieSceneConditionExtensions::GetTrackCondition(Track.Get()));
	});

	It("keeps section, track and row conditions independent", [this]()
	{
		UMovieSceneConditionExtensions::SetSectionCondition(Section.Get(), UMovieScenePlatformCondition::StaticClass());
		TestNull(TEXT("Track untouched by a section edit"), UMovieSceneConditionExtensions::GetTrackCondition(Track.Get()));
		TestNull(TEXT("Row untouched by a section edit"), UMovieSceneConditionExtensions::GetTrackRowCondition(Track.Get(), 3));
		UMovieSceneConditionExtensions::SetTrackCondition(Track.Get(), UMovieScenePlatformCondition::StaticClass());
		UMovieSceneConditionExtensions::ClearSectionCondition(Section.Get());
		TestNull(TEXT("Section cleared"), UMovieSceneConditionExtensions::GetSectionCondition(Section.Get()));
		UMovieSceneCondition* TrackCondition = UMovieSceneConditionExtensions::GetTrackCondition(Track.Get());
		if (TestNotNull(TEXT("Track condition survives the section clear"), TrackCondition))
		{
			TestEqual(TEXT("Track condition owner"), TrackCondition->GetOuter(), static_cast<UObject*>(Track.Get()));
		}
		TestNull(TEXT("Row untouched by track edits"), UMovieSceneConditionExtensions::GetTrackRowCondition(Track.Get(), 3));
	});

	It("retains diagnostics for native callers without a script frame", [this]()
	{
		TestNull(TEXT("Native caller has no script frame"), FFrame::GetThreadLocalTopStackFrame());
		int32 ErrorCount = 0;
		FScopedScriptExceptionHandler ExceptionHandler([this, &ErrorCount](ELogVerbosity::Type Verbosity, const TCHAR* Message, const TCHAR*)
		{
			++ErrorCount;
			TestEqual(TEXT("Native error severity"), Verbosity, ELogVerbosity::Error);
			TestEqual(TEXT("Native diagnostic"), FString(Message), FString(TEXT("Cannot get condition on a null section")));
		});
		TestNull(TEXT("Safe default"), UMovieSceneConditionExtensions::GetSectionCondition(nullptr));
		TestEqual(TEXT("One native diagnostic"), ErrorCount, 1);
	});
}

#endif
