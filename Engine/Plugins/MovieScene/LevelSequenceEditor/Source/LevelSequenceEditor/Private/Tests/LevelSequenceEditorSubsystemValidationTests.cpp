// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Components/SceneComponent.h"
#include "Containers/Array.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/UnrealMemory.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "LevelSequence.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "Misc/Timecode.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneFolder.h"
#include "MovieScenePossessable.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Scripting/SequencerModuleScriptingLayer.h"
#include "SequencerUtilities.h"
#include "Templates/SharedPointer.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::LevelSequenceEditor::SubsystemTests
{
	/**
	 * One reflected call to a UFUNCTION, made through ProcessEvent so it runs inside a script frame the way
	 * Python runs it. Script errors raised during the call are captured instead of being reported to other
	 * listeners.
	 */
	class FSubsystemScriptCall
	{
	public:
		FSubsystemScriptCall(UObject* InTarget, FName FunctionName)
			: Target(InTarget)
			, Function(InTarget->FindFunctionChecked(FunctionName))
		{
			Params = static_cast<uint8*>(FMemory::Malloc(FMath::Max<int32>(Function->ParmsSize, 1), Function->GetMinAlignment()));
			Function->InitializeStruct(Params);
		}

		~FSubsystemScriptCall()
		{
			Function->DestroyStruct(Params);
			FMemory::Free(Params);
		}

		FSubsystemScriptCall(const FSubsystemScriptCall&) = delete;
		FSubsystemScriptCall& operator=(const FSubsystemScriptCall&) = delete;

		/** The storage of the named parameter or of "ReturnValue"; ValueType must match the property's C++ type. */
		template<typename ValueType>
		ValueType& Param(FName Name)
		{
			FProperty* Property = Function->FindPropertyByName(Name);
			check(Property);
			return *Property->ContainerPtrToValuePtr<ValueType>(Params);
		}

		/** Invokes the function and returns the script errors it raised, one per line. */
		FString CallAndCaptureErrors()
		{
			FString Errors;
			FScopedClaimScriptException Claim;
			const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
				[&Errors](const UObject* ActiveObject, const FFrame& StackFrame, const FBlueprintExceptionInfo& Info)
				{
					if (!Errors.IsEmpty())
					{
						Errors += TEXT("\n");
					}
					Errors += Info.GetDescription().ToString();
				});
			Target->ProcessEvent(Function, Params);
			FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
			return Errors;
		}

	private:
		UObject* Target;
		UFunction* Function;
		uint8* Params = nullptr;
	};

	/** A Sequencer on a transient level sequence outside the Level Sequence editor, standing in for another host such as Motion Design, closed again on destruction */
	struct FOtherHostSequencer
	{
		FOtherHostSequencer()
		{
			Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage()));
			Sequence->Initialize();

			FSequencerInitParams InitParams;
			InitParams.RootSequence = Sequence.Get();
			InitParams.PlaybackContext = GEditor->GetEditorWorldContext().World();
			InitParams.ViewParams.UniqueName = TEXT("LevelSequenceEditorSubsystemOtherHost");
			Sequencer = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer")).CreateSequencer(InitParams);
		}

		~FOtherHostSequencer()
		{
			Sequencer->Close();
		}

		TStrongObjectPtr<ULevelSequence> Sequence;
		TSharedPtr<ISequencer> Sequencer;
	};

	/** The scripting layer of the Sequencer's view model, which identifies the Sequencer a subsystem lookup resolved to */
	static USequencerScriptingLayer* GetScriptingLayerOf(const ISequencer& InSequencer)
	{
		return InSequencer.GetViewModel()->GetScriptingLayer();
	}

	/** A level sequence asset with one actor possessable and one root folder. */
	struct FBindingSequence
	{
		explicit FBindingSequence(const TCHAR* Name)
		{
			const FString PackagePath = FString::Printf(TEXT("/Game/Automation/LevelSequenceEditorSubsystem/%s_%s"), Name, *FGuid::NewGuid().ToString());
			Package.Reset(CreatePackage(*PackagePath));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();

			UMovieScene* MovieScene = Sequence->GetMovieScene();
			BindingID = MovieScene->AddPossessable(TEXT("Binding"), AActor::StaticClass());

			Folder = NewObject<UMovieSceneFolder>(MovieScene, NAME_None, RF_Transactional);
			Folder->SetFolderName(TEXT("Folder"));
			MovieScene->AddRootFolder(Folder);

			Package->SetDirtyFlag(false);
		}

		~FBindingSequence()
		{
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		FMovieSceneBindingProxy GetBindingProxy() const
		{
			return FMovieSceneBindingProxy(BindingID, Sequence.Get());
		}

		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		FGuid BindingID;
		UMovieSceneFolder* Folder = nullptr;
	};

	/** Restores the dirty state of the editor world's package, which spawning and destroying actors changes. */
	struct FEditorWorldDirtyGuard
	{
		explicit FEditorWorldDirtyGuard(const UWorld* World)
			: Package(World ? World->GetOutermost() : nullptr)
			, bWasDirty(Package && Package->IsDirty())
		{
		}

		~FEditorWorldDirtyGuard()
		{
			if (Package)
			{
				Package->SetDirtyFlag(bWasDirty);
			}
		}

		UPackage* Package;
		bool bWasDirty;
	};

	/** Closes any open sequence on exit so one test's Sequencer never leaks into the next. */
	struct FCloseSequenceOnExit
	{
		~FCloseSequenceOnExit()
		{
			ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
		}
	};

	/** The number of object bindings in the movie scene, read through the const accessor. */
	int32 GetBindingCount(const UMovieScene* MovieScene)
	{
		return MovieScene->GetBindings().Num();
	}

	ULevelSequenceEditorSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>() : nullptr;
	}

	FString CallWithBindings(ULevelSequenceEditorSubsystem* Subsystem, FName FunctionName, FName ParamName, const TArray<FMovieSceneBindingProxy>& Bindings)
	{
		FSubsystemScriptCall Call(Subsystem, FunctionName);
		Call.Param<TArray<FMovieSceneBindingProxy>>(ParamName) = Bindings;
		return Call.CallAndCaptureErrors();
	}

	FString CallWithActors(ULevelSequenceEditorSubsystem* Subsystem, FName FunctionName, const TArray<AActor*>& Actors, const FMovieSceneBindingProxy& Binding)
	{
		FSubsystemScriptCall Call(Subsystem, FunctionName);
		Call.Param<TArray<AActor*>>(TEXT("Actors")) = Actors;
		Call.Param<FMovieSceneBindingProxy>(TEXT("ObjectBinding")) = Binding;
		return Call.CallAndCaptureErrors();
	}

	FString CallWithBinding(ULevelSequenceEditorSubsystem* Subsystem, FName FunctionName, const FMovieSceneBindingProxy& Binding)
	{
		FSubsystemScriptCall Call(Subsystem, FunctionName);
		Call.Param<FMovieSceneBindingProxy>(TEXT("ObjectBinding")) = Binding;
		return Call.CallAndCaptureErrors();
	}

	FString CallRebindComponent(ULevelSequenceEditorSubsystem* Subsystem, const TArray<FMovieSceneBindingProxy>& Bindings, FName ComponentName)
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("RebindComponent"));
		Call.Param<TArray<FMovieSceneBindingProxy>>(TEXT("ComponentBindings")) = Bindings;
		Call.Param<FName>(TEXT("ComponentName")) = ComponentName;
		return Call.CallAndCaptureErrors();
	}

	/** Resets the emulated network mask to All on exit, so one test's mask choice never leaks into the next. */
	struct FResetEmulatedNetworkMaskOnExit
	{
		~FResetEmulatedNetworkMaskOnExit()
		{
			if (ULevelSequenceEditorSubsystem* const Subsystem = GetSubsystem())
			{
				Subsystem->SetEmulatedNetworkMask(EMovieSceneServerClientMask::All);
			}
		}
	};
} // namespace UE::LevelSequenceEditor::SubsystemTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSubsystemNoSequencerTest,
	"Sequencer.LevelSequenceEditor.Subsystem.NoSequencer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSubsystemNoSequencerTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::SubsystemTests;

	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();

	const FString NoSequencer(TEXT("No level sequence is open in Sequencer"));
	const auto ErrorOf = [Subsystem](FName FunctionName)
	{
		FSubsystemScriptCall Call(Subsystem, FunctionName);
		return Call.CallAndCaptureErrors();
	};

	TestTrue(TEXT("CopyFolders raises"), ErrorOf(TEXT("CopyFolders")).Contains(NoSequencer));
	TestTrue(TEXT("CopyBindings raises"), ErrorOf(TEXT("CopyBindings")).Contains(NoSequencer));
	TestTrue(TEXT("PasteBindings raises"), ErrorOf(TEXT("PasteBindings")).Contains(NoSequencer));
	TestTrue(TEXT("SnapSectionsToTimelineUsingSourceTimecode raises"), ErrorOf(TEXT("SnapSectionsToTimelineUsingSourceTimecode")).Contains(NoSequencer));
	TestTrue(TEXT("SyncSectionsUsingSourceTimecode raises"), ErrorOf(TEXT("SyncSectionsUsingSourceTimecode")).Contains(NoSequencer));
	TestTrue(TEXT("FixActorReferences raises"), ErrorOf(TEXT("FixActorReferences")).Contains(NoSequencer));
	TestTrue(TEXT("AddActorsToBinding raises"), ErrorOf(TEXT("AddActorsToBinding")).Contains(NoSequencer));
	TestTrue(TEXT("ReplaceBindingWithActors raises"), ErrorOf(TEXT("ReplaceBindingWithActors")).Contains(NoSequencer));
	TestTrue(TEXT("RemoveActorsFromBinding raises"), ErrorOf(TEXT("RemoveActorsFromBinding")).Contains(NoSequencer));
	TestTrue(TEXT("RemoveAllBindings raises"), ErrorOf(TEXT("RemoveAllBindings")).Contains(NoSequencer));
	TestTrue(TEXT("RemoveInvalidBindings raises"), ErrorOf(TEXT("RemoveInvalidBindings")).Contains(NoSequencer));
	TestTrue(TEXT("RebindComponent raises"), ErrorOf(TEXT("RebindComponent")).Contains(NoSequencer));
	TestTrue(TEXT("GetEmulatedNetworkMask raises"), ErrorOf(TEXT("GetEmulatedNetworkMask")).Contains(NoSequencer));
	TestTrue(TEXT("SetEmulatedNetworkMask raises"), ErrorOf(TEXT("SetEmulatedNetworkMask")).Contains(NoSequencer));
	TestTrue(TEXT("DiscardPreAnimatedState raises"), ErrorOf(TEXT("DiscardPreAnimatedState")).Contains(NoSequencer));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSubsystemNetworkEmulationTest,
	"Sequencer.LevelSequenceEditor.Subsystem.NetworkEmulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSubsystemNetworkEmulationTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::SubsystemTests;

	ULevelSequenceEditorSubsystem* const Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	const FBindingSequence Fixture(TEXT("NetworkEmulation"));
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	const FCloseSequenceOnExit CloseOnExit;
	const FResetEmulatedNetworkMaskOnExit ResetMaskOnExit;

	TestTrue(TEXT("Defaults to All"), Subsystem->GetEmulatedNetworkMask() == EMovieSceneServerClientMask::All);

	Subsystem->SetEmulatedNetworkMask(EMovieSceneServerClientMask::Client);
	TestTrue(TEXT("Reads back Client"), Subsystem->GetEmulatedNetworkMask() == EMovieSceneServerClientMask::Client);

	Subsystem->SetEmulatedNetworkMask(EMovieSceneServerClientMask::Server);
	TestTrue(TEXT("Reads back Server"), Subsystem->GetEmulatedNetworkMask() == EMovieSceneServerClientMask::Server);

	{
		FSubsystemScriptCall Call(Subsystem, TEXT("SetEmulatedNetworkMask"));
		Call.Param<EMovieSceneServerClientMask>(TEXT("NetworkMask")) = EMovieSceneServerClientMask::None;
		TestTrue(TEXT("None raises"), Call.CallAndCaptureErrors().Contains(TEXT("cannot set the emulation mask to None")));
	}
	TestTrue(TEXT("Mask unchanged after None"), Subsystem->GetEmulatedNetworkMask() == EMovieSceneServerClientMask::Server);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSubsystemActiveSequencerTest,
	"Sequencer.LevelSequenceEditor.Subsystem.ActiveSequencer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSubsystemActiveSequencerTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::SubsystemTests;

	ULevelSequenceEditorSubsystem* const Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();

	// CloseLevelSequence closes only the Level Sequence editor. A Sequencer another host already has open on a level sequence, such as
	// Motion Design's, stays and would win the fallback over the fixture's, so that check runs only from a clean start.
	const bool bNoOtherSequencer = Subsystem->GetScriptingLayer() == nullptr;

	// A Sequencer another host created on a level sequence before the Level Sequence editor opened
	const FOtherHostSequencer OtherHost;

	{
		const FBindingSequence Fixture(TEXT("ActiveSequencer"));
		if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
		{
			return false;
		}
		const FCloseSequenceOnExit CloseOnExit;

		const TSharedPtr<ISequencer> EditorSequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		if (!TestTrue(TEXT("The Level Sequence editor has a Sequencer"), EditorSequencer.IsValid()))
		{
			return false;
		}

		USequencerScriptingLayer* const EditorLayer = GetScriptingLayerOf(*EditorSequencer);
		TestTrue(TEXT("Addresses the Level Sequence editor's Sequencer"), EditorLayer && Subsystem->GetScriptingLayer() == EditorLayer);
	}

	if (bNoOtherSequencer)
	{
		USequencerScriptingLayer* const OtherHostLayer = GetScriptingLayerOf(*OtherHost.Sequencer);
		TestTrue(TEXT("Falls back to the other host's Sequencer once the Level Sequence editor closes"), OtherHostLayer && Subsystem->GetScriptingLayer() == OtherHostLayer);
	}
	else
	{
		AddInfo(TEXT("Skipped the fallback check, another host's Sequencer was already open"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSubsystemClipboardTest,
	"Sequencer.LevelSequenceEditor.Subsystem.Clipboard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSubsystemClipboardTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::SubsystemTests;

	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	FBindingSequence Fixture(TEXT("Clipboard"));
	FBindingSequence Foreign(TEXT("ClipboardForeign"));
	UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
	UMovieSceneFloatTrack* SourceTrack = MovieScene->AddTrack<UMovieSceneFloatTrack>();
	UMovieSceneSection* SourceSection = SourceTrack ? SourceTrack->CreateNewSection() : nullptr;
	if (!TestNotNull(TEXT("Source track"), SourceTrack) || !TestNotNull(TEXT("Source section"), SourceSection) || !SourceTrack || !SourceSection)
	{
		return false;
	}
	SourceSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(30)));
	SourceTrack->AddSection(*SourceSection);
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;

	const FString FocusedError(TEXT("must belong to the focused level sequence"));

	const int32 BindingCountBefore = GetBindingCount(MovieScene);
	const int32 RootFolderCountBefore = MovieScene->GetRootFolders().Num();
	const int32 RootTrackCountBefore = MovieScene->GetTracks().Num();
	const int32 SourceSectionCountBefore = SourceTrack->GetAllSections().Num();

	{
		FSubsystemScriptCall Call(Subsystem, TEXT("CopyBindings"));
		Call.Param<TArray<FMovieSceneBindingProxy>>(TEXT("Bindings")) = { Fixture.GetBindingProxy(), Foreign.GetBindingProxy() };
		TestTrue(TEXT("CopyBindings rejects a foreign binding"), Call.CallAndCaptureErrors().Contains(FocusedError));
	}
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("CopyFolders"));
		Call.Param<TArray<UMovieSceneFolder*>>(TEXT("Folders")) = { Fixture.Folder, Foreign.Folder };
		TestTrue(TEXT("CopyFolders rejects a foreign folder"), Call.CallAndCaptureErrors().Contains(FocusedError));
	}
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("CopyFolders"));
		Call.Param<TArray<UMovieSceneFolder*>>(TEXT("Folders")) = { nullptr };
		TestTrue(TEXT("CopyFolders rejects a null folder"), Call.CallAndCaptureErrors().Contains(FocusedError));
	}
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteBindings"));
		Call.Param<FString>(TEXT("TextToImport")) = TEXT("not clipboard text");
		Call.Param<FMovieScenePasteBindingsParams>(TEXT("PasteBindingsParams")).Bindings = { Foreign.GetBindingProxy() };
		TestTrue(TEXT("PasteBindings rejects a foreign destination binding"), Call.CallAndCaptureErrors().Contains(TEXT("destination bindings must belong to the focused level sequence")));
	}
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteBindings"));
		Call.Param<FString>(TEXT("TextToImport")) = TEXT("not clipboard text");
		const FString Errors = Call.CallAndCaptureErrors();
		TestFalse(TEXT("PasteBindings raises when nothing could be pasted"), Errors.IsEmpty());
		TestFalse(TEXT("PasteBindings returns false"), Call.Param<bool>(TEXT("ReturnValue")));
	}
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteFolders"));
		Call.Param<FString>(TEXT("TextToImport")) = TEXT("not clipboard text");
		Call.Param<FMovieScenePasteFoldersParams>(TEXT("PasteFoldersParams")).Sequence = Fixture.Sequence.Get();
		TestTrue(TEXT("PasteFolders raises when nothing could be pasted"), Call.CallAndCaptureErrors().Contains(TEXT("No folders were pasted")));
	}
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteFolders"));
		Call.Param<FString>(TEXT("TextToImport")) = TEXT("not clipboard text");
		TestTrue(TEXT("PasteFolders requires a destination sequence"), Call.CallAndCaptureErrors().Contains(TEXT("A destination sequence is required")));
	}
	{
		const int32 ForeignChildFoldersBefore = Foreign.Folder->GetChildFolders().Num();
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteFolders"));
		Call.Param<FString>(TEXT("TextToImport")) = TEXT("not clipboard text");
		FMovieScenePasteFoldersParams& Params = Call.Param<FMovieScenePasteFoldersParams>(TEXT("PasteFoldersParams"));
		Params.Sequence = Fixture.Sequence.Get();
		Params.ParentFolder = Foreign.Folder;
		TestTrue(TEXT("PasteFolders rejects a parent folder of another sequence"), Call.CallAndCaptureErrors().Contains(TEXT("parent folder must belong to the destination level sequence")));
		TestEqual(TEXT("The foreign parent folder gains no child"), Foreign.Folder->GetChildFolders().Num(), ForeignChildFoldersBefore);
	}
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteTracks"));
		Call.Param<FString>(TEXT("TextToImport")) = TEXT("not clipboard text");
		TestTrue(TEXT("PasteTracks requires a destination"), Call.CallAndCaptureErrors().Contains(TEXT("A destination sequence or binding is required")));
	}
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteTracks"));
		Call.Param<FString>(TEXT("TextToImport")) = TEXT("not clipboard text");
		Call.Param<FMovieScenePasteTracksParams>(TEXT("PasteTracksParams")).Bindings = { FMovieSceneBindingProxy(FGuid::NewGuid(), Fixture.Sequence.Get()) };
		TestTrue(TEXT("PasteTracks rejects a destination binding that does not exist"), Call.CallAndCaptureErrors().Contains(TEXT("destination binding must belong to its level sequence")));
	}
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteTracks"));
		Call.Param<FString>(TEXT("TextToImport")) = TEXT("not clipboard text");
		Call.Param<FMovieScenePasteTracksParams>(TEXT("PasteTracksParams")).Sequence = Fixture.Sequence.Get();
		TestTrue(TEXT("PasteTracks raises when nothing could be pasted"), Call.CallAndCaptureErrors().Contains(TEXT("No tracks were pasted")));
	}
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteSections"));
		Call.Param<FString>(TEXT("TextToImport")) = TEXT("not clipboard text");
		TestTrue(TEXT("PasteSections requires a destination"), Call.CallAndCaptureErrors().Contains(TEXT("A destination track or decoration is required")));
	}
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteSections"));
		Call.Param<FString>(TEXT("TextToImport")) = TEXT("not clipboard text");
		Call.Param<FMovieScenePasteSectionsParams>(TEXT("PasteSectionsParams")).DecorationTargets.AddDefaulted();
		TestTrue(TEXT("PasteSections rejects an empty decoration target"), Call.CallAndCaptureErrors().Contains(TEXT("requires a container or a decoration")));
	}

	TestEqual(TEXT("Rejected clipboard calls add no bindings"), GetBindingCount(MovieScene), BindingCountBefore);
	TestEqual(TEXT("Rejected clipboard calls add no folders"), MovieScene->GetRootFolders().Num(), RootFolderCountBefore);
	TestEqual(TEXT("Rejected clipboard calls add no tracks"), MovieScene->GetTracks().Num(), RootTrackCountBefore);
	TestEqual(TEXT("Rejected clipboard calls add no sections"), SourceTrack->GetAllSections().Num(), SourceSectionCountBefore);

	// Bindings round trip: the pasted binding is a new possessable that carries the copied name.
	{
		FString BindingText;
		{
			FSubsystemScriptCall Call(Subsystem, TEXT("CopyBindings"));
			Call.Param<TArray<FMovieSceneBindingProxy>>(TEXT("Bindings")) = { Fixture.GetBindingProxy() };
			TestTrue(TEXT("CopyBindings raises no error"), Call.CallAndCaptureErrors().IsEmpty());
			BindingText = Call.Param<FString>(TEXT("ExportedText"));
		}
		TestFalse(TEXT("CopyBindings exports text"), BindingText.IsEmpty());
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteBindings"));
		Call.Param<FString>(TEXT("TextToImport")) = BindingText;
		TestTrue(TEXT("PasteBindings raises no error"), Call.CallAndCaptureErrors().IsEmpty());
		const TArray<FMovieSceneBindingProxy>& Pasted = Call.Param<TArray<FMovieSceneBindingProxy>>(TEXT("OutObjectBindings"));
		TestTrue(TEXT("PasteBindings reports success"), Call.Param<bool>(TEXT("ReturnValue")));
		TestEqual(TEXT("PasteBindings reports one binding"), Pasted.Num(), 1);
		TestEqual(TEXT("PasteBindings adds one binding to the sequence"), GetBindingCount(MovieScene), BindingCountBefore + 1);
		if (Pasted.Num() == 1)
		{
			TestTrue(TEXT("The pasted binding is new"), Pasted[0].BindingID != Fixture.BindingID);
			const FMovieScenePossessable* PastedPossessable = MovieScene->FindPossessable(Pasted[0].BindingID);
			if (TestNotNull(TEXT("The pasted binding is a possessable of the sequence"), PastedPossessable))
			{
				TestEqual(TEXT("The pasted binding keeps the copied name"), PastedPossessable->GetName(), FString(TEXT("Binding")));
			}
			TestNotNull(TEXT("The original binding is untouched"), MovieScene->FindPossessable(Fixture.BindingID));
		}
	}

	// Folders round trip: the pasted folder is a new root folder with the copied name.
	{
		FString FoldersText;
		{
			FSubsystemScriptCall Call(Subsystem, TEXT("CopyFolders"));
			Call.Param<TArray<UMovieSceneFolder*>>(TEXT("Folders")) = { Fixture.Folder };
			TestTrue(TEXT("CopyFolders raises no error"), Call.CallAndCaptureErrors().IsEmpty());
			FoldersText = Call.Param<FString>(TEXT("FoldersExportedText"));
		}
		TestFalse(TEXT("CopyFolders exports text"), FoldersText.IsEmpty());
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteFolders"));
		Call.Param<FString>(TEXT("TextToImport")) = FoldersText;
		Call.Param<FMovieScenePasteFoldersParams>(TEXT("PasteFoldersParams")).Sequence = Fixture.Sequence.Get();
		TestTrue(TEXT("PasteFolders raises no error"), Call.CallAndCaptureErrors().IsEmpty());
		const TArray<UMovieSceneFolder*>& Pasted = Call.Param<TArray<UMovieSceneFolder*>>(TEXT("OutFolders"));
		TestTrue(TEXT("PasteFolders reports success"), Call.Param<bool>(TEXT("ReturnValue")));
		TestEqual(TEXT("PasteFolders adds one root folder"), MovieScene->GetRootFolders().Num(), RootFolderCountBefore + 1);
		if (TestEqual(TEXT("PasteFolders reports one folder"), Pasted.Num(), 1))
		{
			TestTrue(TEXT("The pasted folder is new"), Pasted[0] != Fixture.Folder);
			TestTrue(TEXT("The pasted folder belongs to the sequence"), IsValid(Pasted[0]) && Pasted[0]->GetTypedOuter<UMovieScene>() == MovieScene);
			TestEqual(TEXT("The pasted folder keeps the copied name"), Pasted[0]->GetFolderName(), Fixture.Folder->GetFolderName());
		}
	}

	// Tracks round trip: the pasted track is a new root-level track of the same class.
	{
		FString TracksText;
		{
			FSubsystemScriptCall Call(Subsystem, TEXT("CopyTracks"));
			Call.Param<TArray<UMovieSceneTrack*>>(TEXT("Tracks")) = { SourceTrack };
			TestTrue(TEXT("CopyTracks raises no error"), Call.CallAndCaptureErrors().IsEmpty());
			TracksText = Call.Param<FString>(TEXT("ExportedText"));
		}
		TestFalse(TEXT("CopyTracks exports text"), TracksText.IsEmpty());
		FSubsystemScriptCall Call(Subsystem, TEXT("PasteTracks"));
		Call.Param<FString>(TEXT("TextToImport")) = TracksText;
		Call.Param<FMovieScenePasteTracksParams>(TEXT("PasteTracksParams")).Sequence = Fixture.Sequence.Get();
		TestTrue(TEXT("PasteTracks raises no error"), Call.CallAndCaptureErrors().IsEmpty());
		const TArray<UMovieSceneTrack*>& Pasted = Call.Param<TArray<UMovieSceneTrack*>>(TEXT("OutTracks"));
		TestTrue(TEXT("PasteTracks reports success"), Call.Param<bool>(TEXT("ReturnValue")));
		TestEqual(TEXT("PasteTracks adds one root-level track"), MovieScene->GetTracks().Num(), RootTrackCountBefore + 1);
		if (TestEqual(TEXT("PasteTracks reports one track"), Pasted.Num(), 1))
		{
			TestTrue(TEXT("The pasted track is a new track of the copied class"), Pasted[0] != SourceTrack && Pasted[0]->IsA<UMovieSceneFloatTrack>());
			TestEqual(TEXT("The pasted track carries the copied section"), Pasted[0]->GetAllSections().Num(), SourceSectionCountBefore);
		}
		TestEqual(TEXT("The source track keeps its sections"), SourceTrack->GetAllSections().Num(), SourceSectionCountBefore);
	}

	// Sections round trip: the pasted section lands on the destination track with the copied range.
	{
		FString SectionsText;
		{
			FSubsystemScriptCall Call(Subsystem, TEXT("CopySections"));
			Call.Param<TArray<UMovieSceneSection*>>(TEXT("Sections")) = { SourceSection };
			TestTrue(TEXT("CopySections raises no error"), Call.CallAndCaptureErrors().IsEmpty());
			SectionsText = Call.Param<FString>(TEXT("ExportedText"));
		}
		TestFalse(TEXT("CopySections exports text"), SectionsText.IsEmpty());
		UMovieSceneFloatTrack* DestinationTrack = MovieScene->AddTrack<UMovieSceneFloatTrack>();
		if (TestNotNull(TEXT("Destination track"), DestinationTrack))
		{
			FSubsystemScriptCall Call(Subsystem, TEXT("PasteSections"));
			Call.Param<FString>(TEXT("TextToImport")) = SectionsText;
			FMovieScenePasteSectionsParams& Params = Call.Param<FMovieScenePasteSectionsParams>(TEXT("PasteSectionsParams"));
			Params.AddTarget(DestinationTrack, 0);
			Params.Time = FFrameTime(FFrameNumber(100));
			TestTrue(TEXT("PasteSections raises no error"), Call.CallAndCaptureErrors().IsEmpty());
			const TArray<UMovieSceneSection*>& Pasted = Call.Param<TArray<UMovieSceneSection*>>(TEXT("OutSections"));
			TestTrue(TEXT("PasteSections reports success"), Call.Param<bool>(TEXT("ReturnValue")));
			TestEqual(TEXT("The destination track holds one section"), DestinationTrack->GetAllSections().Num(), 1);
			if (TestEqual(TEXT("PasteSections reports one section"), Pasted.Num(), 1))
			{
				TestTrue(TEXT("The pasted section is on the destination track"), DestinationTrack->GetAllSections().Contains(Pasted[0]));
				TestTrue(TEXT("The pasted section starts at the paste time"), Pasted[0]->GetInclusiveStartFrame() == FFrameNumber(100));
				TestTrue(TEXT("The pasted section keeps the copied length"),
					Pasted[0]->GetRange().Size<FFrameNumber>() == SourceSection->GetRange().Size<FFrameNumber>());
			}
		}
		TestEqual(TEXT("The source track still holds its section"), SourceTrack->GetAllSections().Num(), SourceSectionCountBefore);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSubsystemBindingEditsTest,
	"Sequencer.LevelSequenceEditor.Subsystem.BindingEdits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSubsystemBindingEditsTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::SubsystemTests;

	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}

	FBindingSequence Fixture(TEXT("BindingEdits"));
	FBindingSequence Foreign(TEXT("BindingEditsForeign"));
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;
	FEditorWorldDirtyGuard WorldGuard(World);

	AActor* UnboundActor = World->SpawnActor<AActor>();
	AActor* SecondActor = World->SpawnActor<AActor>();
	ON_SCOPE_EXIT
	{
		if (IsValid(UnboundActor))
		{
			UnboundActor->Destroy();
		}
		if (IsValid(SecondActor))
		{
			SecondActor->Destroy();
		}
	};
	if (!TestNotNull(TEXT("Actor spawns"), UnboundActor) || !TestNotNull(TEXT("Second actor spawns"), SecondActor))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	if (!TestTrue(TEXT("Sequencer is open"), Sequencer.IsValid()))
	{
		return false;
	}
	const auto GetBoundActors = [&Sequencer, &Fixture]()
	{
		Sequencer->ForceEvaluate();
		TArray<UObject*> BoundActors;
		for (const TWeakObjectPtr<>& BoundObject : Sequencer->FindObjectsInCurrentSequence(Fixture.BindingID))
		{
			BoundActors.Add(BoundObject.Get());
		}
		return BoundActors;
	};

	const FMovieSceneBindingProxy LocalBinding = Fixture.GetBindingProxy();
	const FMovieSceneBindingProxy ForeignBinding = Foreign.GetBindingProxy();
	const FMovieSceneBindingProxy InvalidBinding(FGuid(), Fixture.Sequence.Get());
	const FString PossessableError(TEXT("must be a possessable in the focused level sequence"));

	for (const FMovieSceneBindingProxy& BadBinding : { ForeignBinding, InvalidBinding })
	{
		TestTrue(TEXT("AddActorsToBinding rejects the binding"), CallWithActors(Subsystem, TEXT("AddActorsToBinding"), { UnboundActor }, BadBinding).Contains(PossessableError));
		TestTrue(TEXT("ReplaceBindingWithActors rejects the binding"), CallWithActors(Subsystem, TEXT("ReplaceBindingWithActors"), { UnboundActor }, BadBinding).Contains(PossessableError));
		TestTrue(TEXT("RemoveActorsFromBinding rejects the binding"), CallWithActors(Subsystem, TEXT("RemoveActorsFromBinding"), { UnboundActor }, BadBinding).Contains(PossessableError));
		TestTrue(TEXT("RemoveAllBindings rejects the binding"), CallWithBinding(Subsystem, TEXT("RemoveAllBindings"), BadBinding).Contains(PossessableError));
		TestTrue(TEXT("RemoveInvalidBindings rejects the binding"), CallWithBinding(Subsystem, TEXT("RemoveInvalidBindings"), BadBinding).Contains(PossessableError));
	}

	TestTrue(TEXT("AddActorsToBinding rejects a null actor"), CallWithActors(Subsystem, TEXT("AddActorsToBinding"), { nullptr }, LocalBinding).Contains(TEXT("All actors must be valid")));
	TestTrue(TEXT("RemoveActorsFromBinding rejects an empty actor list"), CallWithActors(Subsystem, TEXT("RemoveActorsFromBinding"), {}, LocalBinding).Contains(TEXT("At least one actor to remove is required")));
	TestTrue(TEXT("RemoveActorsFromBinding rejects an actor the binding does not hold"),
		CallWithActors(Subsystem, TEXT("RemoveActorsFromBinding"), { UnboundActor }, LocalBinding).Contains(TEXT("must be bound to the target binding")));
	TestNotNull(TEXT("Binding still exists after rejected edits"), Fixture.Sequence->GetMovieScene()->FindPossessable(Fixture.BindingID));
	TestEqual(TEXT("Rejected edits bind no actors"), GetBoundActors().Num(), 0);
	TestEqual(TEXT("Rejected edits leave the foreign sequence's binding alone"), GetBindingCount(Foreign.Sequence->GetMovieScene()), 1);

	TestTrue(TEXT("RebindComponent requires a component name"), CallRebindComponent(Subsystem, { LocalBinding }, NAME_None).Contains(TEXT("A component name is required")));
	TestTrue(TEXT("RebindComponent rejects a binding that is not a component of an actor"),
		CallRebindComponent(Subsystem, { LocalBinding }, TEXT("StaticMeshComponent0")).Contains(TEXT("must have an actor parent")));
	{
		// The local actor binding fails the actor-parent check before the foreign binding is reached.
		const int32 PossessableCountBefore = Fixture.Sequence->GetMovieScene()->GetPossessableCount();
		TestTrue(TEXT("RebindComponent rejects a list that holds a non-component binding"),
			CallRebindComponent(Subsystem, { LocalBinding, ForeignBinding }, TEXT("StaticMeshComponent0")).Contains(TEXT("must have an actor parent")));
		TestEqual(TEXT("The rejected rebind adds no bindings"), Fixture.Sequence->GetMovieScene()->GetPossessableCount(), PossessableCountBefore);
		TestNotNull(TEXT("The rejected rebind keeps the local binding"), Fixture.Sequence->GetMovieScene()->FindPossessable(Fixture.BindingID));
	}
	TestTrue(TEXT("RebindComponent rejects a foreign binding"),
		CallRebindComponent(Subsystem, { ForeignBinding }, TEXT("StaticMeshComponent0")).Contains(PossessableError));

	// Successful edits change the binding's bound actors exactly as requested.
	TestTrue(TEXT("AddActorsToBinding raises no error"), CallWithActors(Subsystem, TEXT("AddActorsToBinding"), { UnboundActor }, LocalBinding).IsEmpty());
	{
		const TArray<UObject*> Bound = GetBoundActors();
		TestTrue(TEXT("AddActorsToBinding binds exactly the actor"), Bound.Num() == 1 && Bound[0] == UnboundActor);
	}
	TestTrue(TEXT("RemoveActorsFromBinding raises no error"), CallWithActors(Subsystem, TEXT("RemoveActorsFromBinding"), { UnboundActor }, LocalBinding).IsEmpty());
	TestEqual(TEXT("RemoveActorsFromBinding unbinds the actor"), GetBoundActors().Num(), 0);
	TestNotNull(TEXT("RemoveActorsFromBinding keeps the binding"), Fixture.Sequence->GetMovieScene()->FindPossessable(Fixture.BindingID));

	CallWithActors(Subsystem, TEXT("AddActorsToBinding"), { UnboundActor }, LocalBinding);
	TestTrue(TEXT("ReplaceBindingWithActors raises no error"), CallWithActors(Subsystem, TEXT("ReplaceBindingWithActors"), { SecondActor }, LocalBinding).IsEmpty());
	{
		const TArray<UObject*> Bound = GetBoundActors();
		TestTrue(TEXT("ReplaceBindingWithActors leaves exactly the new actor bound"), Bound.Num() == 1 && Bound[0] == SecondActor);
	}
	TestTrue(TEXT("RemoveAllBindings raises no error"), CallWithBinding(Subsystem, TEXT("RemoveAllBindings"), LocalBinding).IsEmpty());
	TestEqual(TEXT("RemoveAllBindings unbinds every actor"), GetBoundActors().Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSubsystemRebindComponentTest,
	"Sequencer.LevelSequenceEditor.Subsystem.RebindComponentToBoundComponent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSubsystemRebindComponentTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::SubsystemTests;

	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}

	FBindingSequence Fixture(TEXT("Rebind"));
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;
	FEditorWorldDirtyGuard WorldGuard(World);

	AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>();
	if (!TestNotNull(TEXT("Actor spawns"), Actor))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		Actor->Destroy();
	};

	const TArray<FMovieSceneBindingProxy> ActorBindings = Subsystem->AddActors({ Actor });
	if (!TestEqual(TEXT("Actor is bound"), ActorBindings.Num(), 1))
	{
		return false;
	}

	UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
	const FName ComponentName = Actor->GetStaticMeshComponent()->GetFName();
	UMovieSceneSequence* BaseSequence = Fixture.Sequence.Get();
	const FGuid ComponentGuid = BaseSequence->CreatePossessable(Actor->GetStaticMeshComponent());
	FMovieScenePossessable* ComponentPossessable = MovieScene->FindPossessable(ComponentGuid);
	if (!TestNotNull(TEXT("Component is possessed"), ComponentPossessable))
	{
		return false;
	}
	ComponentPossessable->SetParent(ActorBindings[0].BindingID, MovieScene);
	MovieScene->AddTrack<UMovieScene3DTransformTrack>(ComponentGuid);
	TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	if (Sequencer)
	{
		Sequencer->ForceEvaluate();
	}

	const FMovieSceneBinding* ComponentBindingBefore = MovieScene->FindBinding(ComponentGuid);
	if (!TestNotNull(TEXT("Component binding exists"), ComponentBindingBefore))
	{
		return false;
	}
	const int32 TrackCountBefore = ComponentBindingBefore->GetTracks().Num();

	const FString Errors = CallRebindComponent(Subsystem, { FMovieSceneBindingProxy(ComponentGuid, Fixture.Sequence.Get()) }, ComponentName);
	TestTrue(TEXT("Rebinding to the bound component raises no error"), Errors.IsEmpty());

	const FMovieSceneBinding* ComponentBindingAfter = MovieScene->FindBinding(ComponentGuid);
	if (TestNotNull(TEXT("Component binding survives"), ComponentBindingAfter))
	{
		TestEqual(TEXT("Component binding keeps its tracks"), ComponentBindingAfter->GetTracks().Num(), TrackCountBefore);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSubsystemRemoveInvalidBindingsTest,
	"Sequencer.LevelSequenceEditor.Subsystem.RemoveInvalidBindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSubsystemRemoveInvalidBindingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::SubsystemTests;

	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}

	FBindingSequence Fixture(TEXT("RemoveInvalid"));
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;
	FEditorWorldDirtyGuard WorldGuard(World);
	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	if (!TestTrue(TEXT("Sequencer is open"), Sequencer.IsValid()))
	{
		return false;
	}

	AActor* StaleActor = World->SpawnActor<AActor>();
	AActor* LiveActor = World->SpawnActor<AActor>();
	ON_SCOPE_EXIT
	{
		if (IsValid(StaleActor))
		{
			StaleActor->Destroy();
		}
		if (IsValid(LiveActor))
		{
			LiveActor->Destroy();
		}
	};
	if (!TestNotNull(TEXT("Actors spawn"), StaleActor) || !TestNotNull(TEXT("Second actor spawns"), LiveActor))
	{
		return false;
	}

	const TArray<FMovieSceneBindingProxy> Bindings = Subsystem->AddActors({ StaleActor, LiveActor });
	if (!TestEqual(TEXT("Both actors are bound"), Bindings.Num(), 2))
	{
		return false;
	}
	const FMovieSceneBindingReferences* References = Fixture.Sequence->GetBindingReferences();
	if (!TestNotNull(TEXT("Binding references"), References))
	{
		return false;
	}
	TestEqual(TEXT("The stale binding references its actor before destruction"), References->GetReferences(Bindings[0].BindingID).Num(), 1);

	StaleActor->Destroy();
	Sequencer->ForceEvaluate();

	TestTrue(TEXT("RemoveInvalidBindings raises no error"), CallWithBinding(Subsystem, TEXT("RemoveInvalidBindings"), Bindings[0]).IsEmpty());
	Sequencer->ForceEvaluate();

	TestEqual(TEXT("The stale object is unbound"), References->GetReferences(Bindings[0].BindingID).Num(), 0);
	TestNotNull(TEXT("The emptied binding itself remains"), Fixture.Sequence->GetMovieScene()->FindPossessable(Bindings[0].BindingID));

	TestEqual(TEXT("The live binding keeps its reference"), References->GetReferences(Bindings[1].BindingID).Num(), 1);
	const TArrayView<TWeakObjectPtr<>> LiveObjects = Sequencer->FindObjectsInCurrentSequence(Bindings[1].BindingID);
	TestTrue(TEXT("The live binding still resolves to its actor"), LiveObjects.Num() == 1 && LiveObjects[0].Get() == LiveActor);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSubsystemFixActorReferencesTest,
	"Sequencer.LevelSequenceEditor.Subsystem.FixActorReferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSubsystemFixActorReferencesTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::SubsystemTests;

	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}

	FBindingSequence Fixture(TEXT("FixReferences"));
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;
	FEditorWorldDirtyGuard WorldGuard(World);
	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	if (!TestTrue(TEXT("Sequencer is open"), Sequencer.IsValid()))
	{
		return false;
	}

	const FString ActorLabel(TEXT("FixActorReferencesAutomationActor"));
	AActor* OriginalActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Actor spawns"), OriginalActor))
	{
		return false;
	}
	OriginalActor->SetActorLabel(ActorLabel);
	const TArray<FMovieSceneBindingProxy> Bindings = Subsystem->AddActors({ OriginalActor });
	if (!TestEqual(TEXT("The actor is bound"), Bindings.Num(), 1))
	{
		OriginalActor->Destroy();
		return false;
	}

	OriginalActor->Destroy();
	AActor* ReplacementActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Replacement spawns"), ReplacementActor))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		if (IsValid(ReplacementActor))
		{
			ReplacementActor->Destroy();
		}
	};
	ReplacementActor->SetActorLabel(ActorLabel);
	Sequencer->ForceEvaluate();

	UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
	const auto BindingsResolvingTo = [&Sequencer, MovieScene](const AActor* Actor)
	{
		int32 Count = 0;
		for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
		{
			for (const TWeakObjectPtr<>& BoundObject : Sequencer->FindObjectsInCurrentSequence(MovieScene->GetPossessable(Index).GetGuid()))
			{
				Count += BoundObject.Get() == Actor ? 1 : 0;
			}
		}
		return Count;
	};
	TestEqual(TEXT("No binding resolves to the replacement before the fix"), BindingsResolvingTo(ReplacementActor), 0);

	{
		FSubsystemScriptCall Call(Subsystem, TEXT("FixActorReferences"));
		TestTrue(TEXT("FixActorReferences raises no error"), Call.CallAndCaptureErrors().IsEmpty());
	}
	Sequencer->ForceEvaluate();

	TestEqual(TEXT("Exactly one binding resolves to the replacement after the fix"), BindingsResolvingTo(ReplacementActor), 1);
	int32 NamedBindings = 0;
	for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
	{
		NamedBindings += MovieScene->GetPossessable(Index).GetName() == ActorLabel ? 1 : 0;
	}
	TestEqual(TEXT("The fix reuses the labelled binding instead of adding another"), NamedBindings, 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSubsystemRebindToDifferentComponentTest,
	"Sequencer.LevelSequenceEditor.Subsystem.RebindComponentToDifferentComponent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSubsystemRebindToDifferentComponentTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::SubsystemTests;

	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}

	FBindingSequence Fixture(TEXT("RebindDifferent"));
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;
	FEditorWorldDirtyGuard WorldGuard(World);
	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	if (!TestTrue(TEXT("Sequencer is open"), Sequencer.IsValid()))
	{
		return false;
	}

	AActor* Actor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Actor spawns"), Actor))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		Actor->Destroy();
	};
	USceneComponent* ComponentA = NewObject<USceneComponent>(Actor, TEXT("RebindComponentA"));
	Actor->SetRootComponent(ComponentA);
	ComponentA->RegisterComponent();
	USceneComponent* ComponentB = NewObject<USceneComponent>(Actor, TEXT("RebindComponentB"));
	ComponentB->SetupAttachment(ComponentA);
	ComponentB->RegisterComponent();

	const TArray<FMovieSceneBindingProxy> ActorBindings = Subsystem->AddActors({ Actor });
	if (!TestEqual(TEXT("The actor is bound"), ActorBindings.Num(), 1))
	{
		return false;
	}
	UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
	UMovieSceneSequence* BaseSequence = Fixture.Sequence.Get();
	const FGuid BindingA = BaseSequence->CreatePossessable(ComponentA);
	FMovieScenePossessable* PossessableA = MovieScene->FindPossessable(BindingA);
	if (!TestNotNull(TEXT("Component A is possessed"), PossessableA))
	{
		return false;
	}
	PossessableA->SetParent(ActorBindings[0].BindingID, MovieScene);
	if (!TestNotNull(TEXT("A track is added to component A's binding"), MovieScene->AddTrack<UMovieScene3DTransformTrack>(BindingA)))
	{
		return false;
	}
	Sequencer->ForceEvaluate();

	TSet<FGuid> GuidsBefore;
	for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
	{
		GuidsBefore.Add(MovieScene->GetPossessable(Index).GetGuid());
	}

	const FString Errors = CallRebindComponent(Subsystem, { FMovieSceneBindingProxy(BindingA, Fixture.Sequence.Get()) }, ComponentB->GetFName());
	TestTrue(TEXT("Rebinding to another component raises no error"), Errors.IsEmpty());

	FGuid BindingB;
	int32 NewBindings = 0;
	for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
	{
		const FGuid Guid = MovieScene->GetPossessable(Index).GetGuid();
		if (!GuidsBefore.Contains(Guid))
		{
			BindingB = Guid;
			++NewBindings;
		}
	}
	if (!TestEqual(TEXT("One binding is created for component B"), NewBindings, 1))
	{
		return false;
	}

	const FMovieSceneBinding* BindingDataB = MovieScene->FindBinding(BindingB);
	if (TestNotNull(TEXT("Component B's binding exists"), BindingDataB))
	{
		TestEqual(TEXT("The track moved to component B's binding"), BindingDataB->GetTracks().Num(), 1);
		TestTrue(TEXT("The moved track keeps its class"), BindingDataB->GetTracks().Num() == 1 && BindingDataB->GetTracks()[0]->IsA<UMovieScene3DTransformTrack>());
	}
	const FMovieSceneBinding* BindingDataA = MovieScene->FindBinding(BindingA);
	TestEqual(TEXT("Component A's binding no longer has the track"), BindingDataA ? BindingDataA->GetTracks().Num() : 0, 0);
	const TArrayView<TWeakObjectPtr<>> BoundToB = Sequencer->FindObjectsInCurrentSequence(BindingB);
	TestTrue(TEXT("Component B's binding resolves to component B"), BoundToB.Num() == 1 && BoundToB[0].Get() == ComponentB);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSubsystemSourceTimecodeTest,
	"Sequencer.LevelSequenceEditor.Subsystem.SourceTimecode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSubsystemSourceTimecodeTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::SubsystemTests;

	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	FBindingSequence Fixture(TEXT("SourceTimecode"));
	UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	const FFrameRate TickResolution = MovieScene->GetTickResolution();

	const auto MakeSection = [MovieScene](const FFrameNumber Start)
	{
		UMovieSceneFloatTrack* Track = MovieScene->AddTrack<UMovieSceneFloatTrack>();
		UMovieSceneSection* Section = Track ? Track->CreateNewSection() : nullptr;
		if (Section)
		{
			Section->SetRange(TRange<FFrameNumber>(Start, Start + 8000));
			Track->AddSection(*Section);
		}
		return Section;
	};
	const FFrameNumber StartTick(4000);
	UMovieSceneSection* FirstSection = MakeSection(StartTick);
	UMovieSceneSection* SecondSection = MakeSection(StartTick);
	UMovieSceneSection* UntimedSection = MakeSection(StartTick);
	if (!TestNotNull(TEXT("First section"), FirstSection) || !TestNotNull(TEXT("Second section"), SecondSection)
		|| !TestNotNull(TEXT("Untimed section"), UntimedSection))
	{
		return false;
	}
	FirstSection->TimecodeSource.Timecode = FTimecode(0, 0, 1, 0, false);
	SecondSection->TimecodeSource.Timecode = FTimecode(0, 0, 3, 0, false);

	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;

	const auto ToTick = [&DisplayRate, &TickResolution](const FTimecode& Timecode)
	{
		return FFrameRate::TransformTime(FFrameTime(Timecode.ToFrameNumber(DisplayRate)), DisplayRate, TickResolution).GetFrame();
	};

	// Sync moves every section but the first by the difference of their source timecodes, relative to the first.
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("SyncSectionsUsingSourceTimecode"));
		Call.Param<TArray<UMovieSceneSection*>>(TEXT("Sections")) = { FirstSection, SecondSection };
		TestTrue(TEXT("SyncSectionsUsingSourceTimecode raises no error"), Call.CallAndCaptureErrors().IsEmpty());
	}
	TestTrue(TEXT("Sync leaves the first section in place"), FirstSection->GetInclusiveStartFrame() == StartTick);
	const FFrameNumber ExpectedSecondStart = StartTick + (ToTick(SecondSection->TimecodeSource.Timecode) - ToTick(FirstSection->TimecodeSource.Timecode));
	TestTrue(TEXT("Sync moves the second section by the timecode difference"), SecondSection->GetInclusiveStartFrame() == ExpectedSecondStart);
	TestTrue(TEXT("Sync keeps the second section's length"), SecondSection->GetRange().Size<FFrameNumber>() == FFrameNumber(8000));

	// Snap moves each section with a source timecode to that timecode on the timeline, and skips default timecodes.
	{
		FSubsystemScriptCall Call(Subsystem, TEXT("SnapSectionsToTimelineUsingSourceTimecode"));
		Call.Param<TArray<UMovieSceneSection*>>(TEXT("Sections")) = { FirstSection, SecondSection, UntimedSection };
		TestTrue(TEXT("SnapSectionsToTimelineUsingSourceTimecode raises no error"), Call.CallAndCaptureErrors().IsEmpty());
	}
	TestTrue(TEXT("Snap moves the first section to its source timecode"), FirstSection->GetInclusiveStartFrame() == ToTick(FirstSection->TimecodeSource.Timecode));
	TestTrue(TEXT("Snap moves the second section to its source timecode"), SecondSection->GetInclusiveStartFrame() == ToTick(SecondSection->TimecodeSource.Timecode));
	TestTrue(TEXT("Snap leaves a section with the default timecode in place"), UntimedSection->GetInclusiveStartFrame() == StartTick);
	TestTrue(TEXT("Snap keeps section lengths"), FirstSection->GetRange().Size<FFrameNumber>() == FFrameNumber(8000));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
