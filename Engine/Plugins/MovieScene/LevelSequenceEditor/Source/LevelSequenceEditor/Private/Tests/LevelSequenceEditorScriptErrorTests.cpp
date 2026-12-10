// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AsyncFunctionResult/AsyncFunctionResultContext.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Bindings/MovieSceneReplaceableActorBinding.h"
#include "Bindings/MovieSceneSpawnableActorBinding.h"
#include "Camera/CameraActor.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "IAssetTools.h"
#include "ISequencer.h"
#include "Internationalization/Text.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorTestPermissionProvider.h"
#include "LevelSequenceEditorTestScriptCall.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Math/NumericLimits.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Optional.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneBindingReferences.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneSubSection.h"
#include "SequencerSettings.h"
#include "SequencerUtilities.h"
#include "Tasks/Task.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/SubclassOf.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "UObject/Package.h"
#include "UObject/ScriptInterface.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace UE::LevelSequenceEditor::Tests
{
	/** Speed of the motion keyed for the fixture's actor, so its X location identifies the evaluated time. */
	constexpr double KeyedUnitsPerSecond = 300.0;

	/** Binds Actor as a possessable of Sequence whose transform track moves Location.X linearly by KeyedUnitsPerSecond from time 0. */
	bool BindActorWithLinearMotion(ULevelSequence& Sequence, AActor& Actor, UWorld& World)
	{
		UMovieScene* MovieScene = Sequence.GetMovieScene();
		const FGuid Guid = MovieScene->AddPossessable(Actor.GetActorLabel(), Actor.GetClass());
		Sequence.BindPossessableObject(Guid, Actor, &World);
		UMovieScene3DTransformTrack* Track = MovieScene->AddTrack<UMovieScene3DTransformTrack>(Guid);
		UMovieScene3DTransformSection* Section = Track ? Cast<UMovieScene3DTransformSection>(Track->CreateNewSection()) : nullptr;
		if (!Section)
		{
			return false;
		}
		Section->SetRange(TRange<FFrameNumber>::All());
		Track->AddSection(*Section);
		FMovieSceneDoubleChannel* LocationX = Section->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(0);
		if (!LocationX)
		{
			return false;
		}
		LocationX->AddLinearKey(FFrameNumber(0), 0.0);
		LocationX->AddLinearKey(MovieScene->GetTickResolution().AsFrameNumber(4.0), 4.0 * KeyedUnitsPerSecond);
		return true;
	}

	/** Which fixture sequence animates the fixture's keyed actor. */
	enum class EKeyedActorOwner
	{
		None,
		Root,
		Child,
	};

	/** Layout of the fixture's sub-sequence within its root sequence. */
	struct FFixtureOptions
	{
		/** Where the sub-section starts in the root sequence, so local and global times differ by this offset. */
		double SubSectionStartSeconds = 0.0;

		/** Tick resolution of the sub-sequence when it should differ from the root's. */
		TOptional<FFrameRate> ChildTickResolution;

		/** The sequence that moves a camera actor with keyed linear motion, if any. */
		EKeyedActorOwner KeyedActorOwner = EKeyedActorOwner::None;
	};

	/** A level sequence asset with one sub-section, opened in Sequencer for the fixture's lifetime. */
	struct FOpenSequenceFixture
	{
		explicit FOpenSequenceFixture(const FFixtureOptions& Options = FFixtureOptions())
		{
			FolderPath = FString::Printf(TEXT("/Game/Automation/LevelSequenceEditorScriptErrors/%s"), *FGuid::NewGuid().ToString());
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			ChildPackage.Reset(CreatePackage(*(FolderPath + TEXT("/Child"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();
			Child.Reset(NewObject<ULevelSequence>(ChildPackage.Get(), TEXT("Child"), RF_Public | RF_Standalone | RF_Transactional));
			Child->Initialize();

			UMovieScene* MovieScene = Sequence->GetMovieScene();
			UMovieScene* ChildMovieScene = Child->GetMovieScene();
			if (Options.ChildTickResolution.IsSet())
			{
				ChildMovieScene->SetTickResolutionDirectly(Options.ChildTickResolution.GetValue());
			}
			const FFrameRate TickResolution = MovieScene->GetTickResolution();
			const int32 Duration = TickResolution.AsFrameNumber(4.0).Value;
			const FFrameNumber SubSectionStart = TickResolution.AsFrameNumber(Options.SubSectionStartSeconds);
			MovieScene->SetPlaybackRange(FFrameNumber(0), SubSectionStart.Value + Duration);
			ChildMovieScene->SetPlaybackRange(FFrameNumber(0), ChildMovieScene->GetTickResolution().AsFrameNumber(4.0).Value);
			UMovieSceneSubTrack* SubTrack = MovieScene->AddTrack<UMovieSceneSubTrack>();
			SubSection = SubTrack ? SubTrack->AddSequence(Child.Get(), SubSectionStart, Duration) : nullptr;

			if (Options.KeyedActorOwner != EKeyedActorOwner::None)
			{
				World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
				if (World)
				{
					bWorldWasDirty = World->GetOutermost()->IsDirty();
					KeyedActor = World->SpawnActor<ACameraActor>();
					ULevelSequence* Owner = Options.KeyedActorOwner == EKeyedActorOwner::Root ? Sequence.Get() : Child.Get();
					bKeyedActorBound = KeyedActor.IsValid() && BindActorWithLinearMotion(*Owner, *KeyedActor, *World);
				}
				bKeyedActorRequested = true;
			}

			Package->SetDirtyFlag(false);
			ChildPackage->SetDirtyFlag(false);
			bOpened = ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence.Get());
			Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		}

		~FOpenSequenceFixture()
		{
			if (bOpened)
			{
				ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
			}
			if (World && KeyedActor.IsValid())
			{
				World->DestroyActor(KeyedActor.Get());
			}
			if (World)
			{
				World->GetOutermost()->SetDirtyFlag(bWorldWasDirty);
			}
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Child->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
			ChildPackage->SetDirtyFlag(false);
		}

		bool IsOpen() const
		{
			const TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin();
			return bOpened && PinnedSequencer && PinnedSequencer->GetRootMovieSceneSequence() == Sequence.Get() && SubSection
				&& (!bKeyedActorRequested || bKeyedActorBound);
		}

		/** The keyed actor's X location, which is KeyedUnitsPerSecond times the evaluated time of its sequence. */
		double GetKeyedActorX() const
		{
			return KeyedActor.IsValid() ? KeyedActor->GetActorLocation().X : TNumericLimits<double>::Max();
		}

		FString FolderPath;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<UPackage> ChildPackage;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<ULevelSequence> Child;
		UMovieSceneSubSection* SubSection = nullptr;
		/** Weak because the fixture outlives frames, and Sequencer requires its owner to hold the only persistent reference. */
		TWeakPtr<ISequencer> Sequencer;
		bool bOpened = false;
		UWorld* World = nullptr;
		bool bWorldWasDirty = false;
		TWeakObjectPtr<AActor> KeyedActor;
		bool bKeyedActorRequested = false;
		bool bKeyedActorBound = false;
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

	/** Denies a content folder in an asset-tools folder filter for the guard's lifetime, as a restricted host does. */
	struct FScopedFolderDenial
	{
		FScopedFolderDenial(TSharedRef<FPathPermissionList> InPermissions, const FString& FolderPath)
			: Permissions(MoveTemp(InPermissions))
			, Owner(*FGuid::NewGuid().ToString())
		{
			Permissions->AddDenyListItem(Owner, FolderPath);
		}

		~FScopedFolderDenial()
		{
			Permissions->UnregisterOwner(Owner);
		}

		TSharedRef<FPathPermissionList> Permissions;
		FName Owner;
	};

	UObject* GetLibrary()
	{
		return ULevelSequenceEditorBlueprintLibrary::StaticClass()->GetDefaultObject();
	}

	ULevelSequenceEditorSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>() : nullptr;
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

	/** Waits for an async result, then runs the checks, which may release the fixture they captured. */
	class FCheckAsyncResult final : public IAutomationLatentCommand
	{
	public:
		FCheckAsyncResult(FAutomationTestBase* InTest, UAsyncFunctionResultVoid* InResult, TFunction<void(UAsyncFunctionResultVoid&)> InCheck)
			: Test(InTest)
			, Result(InResult)
			, Check(MoveTemp(InCheck))
			, Deadline(FPlatformTime::Seconds() + 10.0)
		{
		}

		virtual bool Update() override
		{
			const bool bTimedOut = FPlatformTime::Seconds() >= Deadline;
			if (!bTimedOut && !Result->bIsComplete)
			{
				return false;
			}
			Test->TestFalse(TEXT("The operation finishes within ten seconds"), bTimedOut);
			Check(*Result);
			Check.Reset();
			return true;
		}

	private:
		FAutomationTestBase* Test;
		TStrongObjectPtr<UAsyncFunctionResultVoid> Result;
		TFunction<void(UAsyncFunctionResultVoid&)> Check;
		double Deadline;
	};

	/** The per-user Sequencer settings the Level Sequence Editor reads, available whether or not a Sequencer is open. */
	USequencerSettings* GetLevelSequenceEditorSettings()
	{
		return USequencerSettingsContainer::GetOrCreate<USequencerSettings>(TEXT("LevelSequenceEditor"));
	}

	/** The focused sequence's local playhead in display-rate frames. */
	int32 GetLocalDisplayFrame(ISequencer& Sequencer)
	{
		return ConvertFrameTime(Sequencer.GetLocalTime().Time, Sequencer.GetFocusedTickResolution(), Sequencer.GetFocusedDisplayRate()).RoundToFrame().Value;
	}
} // namespace UE::LevelSequenceEditor::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorNoSequencerErrorTests,
	"AI.Sequencer.LevelSequenceEditorTools.ScriptErrors.NoSequencer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorNoSequencerErrorTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}
	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
	if (!TestFalse(TEXT("No Sequencer is open"), ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer().IsValid()))
	{
		return false;
	}

	auto CallWithoutArguments = [](UObject* Target, FName FunctionName)
	{
		FScriptCall Call(Target, FunctionName);
		return Call.CallAndCaptureErrors();
	};
	TestTrue(TEXT("CopyBindingsToText rejects a closed Sequencer"),
		CallWithoutArguments(Subsystem, TEXT("CopyBindingsToText")).Contains(TEXT("No level sequence is open in Sequencer")));
	TestTrue(TEXT("CopyFoldersToText rejects a closed Sequencer"),
		CallWithoutArguments(Subsystem, TEXT("CopyFoldersToText")).Contains(TEXT("No level sequence is open in Sequencer")));
	TestTrue(TEXT("PasteBindingsFromText rejects a closed Sequencer"),
		CallWithoutArguments(Subsystem, TEXT("PasteBindingsFromText")).Contains(TEXT("No level sequence is open in Sequencer")));
	TestTrue(TEXT("Curve Editor tools reject a closed Sequencer"),
		CallWithoutArguments(Subsystem, TEXT("OpenCurveEditor")).Contains(TEXT("requires an active Sequencer")));
	TestTrue(TEXT("Outliner tools reject a closed Sequencer"),
		CallWithoutArguments(Subsystem, TEXT("GetOutlinerNodes")).Contains(TEXT("No Level Sequence is open in Sequencer")));
	TestTrue(TEXT("SortAllNodes rejects a closed Sequencer"),
		CallWithoutArguments(Subsystem, TEXT("SortAllNodes")).Contains(TEXT("No Level Sequence is open in Sequencer")));
	TestTrue(TEXT("RefreshThumbnails rejects a closed Sequencer"),
		CallWithoutArguments(Subsystem, TEXT("RefreshThumbnails")).Contains(TEXT("No level sequence is open in Sequencer")));

	auto TestFailsWithoutSequencer = [this](const TCHAR* Name, UAsyncFunctionResultVoid* InResult)
	{
		const TStrongObjectPtr<UAsyncFunctionResultVoid> Result(InResult);
		TestTrue(FString::Printf(TEXT("%s fails immediately without a Sequencer"), Name),
			Result->bIsComplete && Result->Error.Contains(TEXT("No sequence is open in Sequencer")));
	};
	TestFailsWithoutSequencer(TEXT("RefreshCurrentLevelSequenceAsync"), Subsystem->RefreshCurrentLevelSequenceAsync());
	TestFailsWithoutSequencer(TEXT("PlayAsync"), Subsystem->PlayAsync());
	TestFailsWithoutSequencer(TEXT("PauseAsync"), Subsystem->PauseAsync());
	TestFailsWithoutSequencer(TEXT("ForceUpdateAsync"), Subsystem->ForceUpdateAsync());
	TestFailsWithoutSequencer(TEXT("SetLockCameraCutToViewportAsync"), Subsystem->SetLockCameraCutToViewportAsync(false));
	TestFailsWithoutSequencer(TEXT("FocusParentSequenceAsync"), Subsystem->FocusParentSequenceAsync());
	TestFailsWithoutSequencer(TEXT("SetPlayheadFrameAsync"), Subsystem->SetPlayheadFrameAsync(0));
	TestFailsWithoutSequencer(TEXT("PlayToFrameAsync"), Subsystem->PlayToFrameAsync(0, 1.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorOpenSequenceErrorTests,
	"AI.Sequencer.LevelSequenceEditorTools.ScriptErrors.OpenSequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorOpenSequenceErrorTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem) || !TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}

	const FEditorWorldDirtyGuard DirtyGuard(World);
	AActor* BoundActor = World->SpawnActor<AActor>();
	ON_SCOPE_EXIT
	{
		if (BoundActor)
		{
			World->DestroyActor(BoundActor);
		}
	};
	if (!TestNotNull(TEXT("Bound actor"), BoundActor))
	{
		return false;
	}

	FOpenSequenceFixture Fixture;
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture.IsOpen()))
	{
		return false;
	}

	const TArray<FMovieSceneBindingProxy> Bindings = Subsystem->AddActors({ BoundActor });
	if (!TestEqual(TEXT("One binding is added for the bound actor"), Bindings.Num(), 1))
	{
		return false;
	}
	const FMovieSceneBindingProxy Binding = Bindings[0];

	auto ConvertBinding = [Subsystem](const FMovieSceneBindingProxy& ObjectBinding, FString& OutError)
	{
		FScriptCall Call(Subsystem, TEXT("ConvertToCustomBinding"));
		Call.Param<FMovieSceneBindingProxy>(TEXT("ObjectBinding")) = ObjectBinding;
		Call.Param<TSubclassOf<UMovieSceneCustomBinding>>(TEXT("BindingType")) = UMovieSceneReplaceableActorBinding::StaticClass();
		OutError = Call.CallAndCaptureErrors();
		return Call.Param<FMovieSceneBindingProxy>(TEXT("ReturnValue"));
	};
	FString FirstConversionError;
	const FMovieSceneBindingProxy Converted = ConvertBinding(Binding, FirstConversionError);
	TestTrue(TEXT("Converting a possessable to a replaceable binding succeeds"), FirstConversionError.IsEmpty() && Converted.BindingID.IsValid());
	if (Converted.BindingID.IsValid())
	{
		TestEqual(TEXT("The converted binding uses the requested type"),
			Subsystem->GetCustomBindingType(Converted).Get(), UMovieSceneReplaceableActorBinding::StaticClass());
		TestNotNull(TEXT("The converted binding is in the sequence"), Fixture.Sequence->GetMovieScene()->FindBinding(Converted.BindingID));

		FString SameTypeError;
		const FMovieSceneBindingProxy Unchanged = ConvertBinding(Converted, SameTypeError);
		TestTrue(TEXT("Converting a binding to the type it already uses raises an error"), SameTypeError.Contains(TEXT("cannot be converted")));
		TestFalse(TEXT("A rejected conversion returns no binding"), Unchanged.BindingID.IsValid());
		TestEqual(TEXT("A rejected conversion keeps the binding's type"),
			Subsystem->GetCustomBindingType(Converted).Get(), UMovieSceneReplaceableActorBinding::StaticClass());
		TestNotNull(TEXT("A rejected conversion keeps the binding"), Fixture.Sequence->GetMovieScene()->FindBinding(Converted.BindingID));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorBindingQueryTests,
	"AI.Sequencer.LevelSequenceEditorTools.ScriptErrors.BindingQueries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorBindingQueryTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}
	const FEditorWorldDirtyGuard DirtyGuard(World);
	AActor* ChildActor = World->SpawnActor<AActor>();
	ON_SCOPE_EXIT
	{
		if (ChildActor)
		{
			World->DestroyActor(ChildActor);
		}
	};
	if (!TestNotNull(TEXT("Child actor"), ChildActor))
	{
		return false;
	}

	FOpenSequenceFixture Fixture;
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture.IsOpen()))
	{
		return false;
	}

	auto ResolveBinding = [Subsystem](const FMovieSceneBindingProxy& Binding, TArray<UObject*>& OutObjects)
	{
		FScriptCall Call(Subsystem, TEXT("GetBoundObjectsForBinding"));
		Call.Param<FMovieSceneBindingProxy>(TEXT("Binding")) = Binding;
		const FString Errors = Call.CallAndCaptureErrors();
		OutObjects = Call.Param<TArray<UObject*>>(TEXT("ReturnValue"));
		return Errors;
	};
	const FGuid ChildGuid = Fixture.Child->GetMovieScene()->AddPossessable(TEXT("ChildBinding"), AActor::StaticClass());
	Fixture.Child->BindPossessableObject(ChildGuid, *ChildActor, World);
	Fixture.Sequencer.Pin()->ForceEvaluate();
	TArray<UObject*> ChildObjects;
	TestTrue(TEXT("A binding of a sub-sequence that is not focused resolves without an error"),
		ResolveBinding(FMovieSceneBindingProxy(ChildGuid, Fixture.Child.Get()), ChildObjects).IsEmpty());
	TestTrue(TEXT("A binding of a sub-sequence that is not focused resolves to its bound actor"),
		ChildObjects.Num() == 1 && ChildObjects[0] == ChildActor);

	TArray<UObject*> MissingObjects;
	TestTrue(TEXT("A binding missing from its sequence is reported as missing"),
		ResolveBinding(FMovieSceneBindingProxy(FGuid::NewGuid(), Fixture.Child.Get()), MissingObjects).Contains(TEXT("does not exist in its level sequence")));
	TestTrue(TEXT("A missing binding resolves to nothing"), MissingObjects.IsEmpty());

	FScriptCall DiscardMissing(Subsystem, TEXT("DiscardPreAnimatedState"));
	DiscardMissing.Param<TArray<FMovieSceneBindingProxy>>(TEXT("Bindings")) = { FMovieSceneBindingProxy(FGuid::NewGuid(), Fixture.Child.Get()) };
	TestTrue(TEXT("DiscardPreAnimatedState names the binding missing from its sequence by index"),
		DiscardMissing.CallAndCaptureErrors().Contains(TEXT("The binding at index 0 does not exist in its level sequence")));

	FScriptCall DiscardUnowned(Subsystem, TEXT("DiscardPreAnimatedState"));
	DiscardUnowned.Param<TArray<FMovieSceneBindingProxy>>(TEXT("Bindings")) = { FMovieSceneBindingProxy(ChildGuid, Fixture.Child.Get()), FMovieSceneBindingProxy(FGuid::NewGuid(), nullptr) };
	TestTrue(TEXT("DiscardPreAnimatedState names the binding without a sequence by index"),
		DiscardUnowned.CallAndCaptureErrors().Contains(TEXT("A valid level sequence of the binding at index 1 is required")));

	const UMovieScene* RootMovieScene = Fixture.Sequence->GetMovieScene();
	const int32 BindingCount = RootMovieScene->GetBindings().Num();
	FScriptCall AddByName(Subsystem, TEXT("AddActorsByName"));
	AddByName.Param<TArray<FString>>(TEXT("ActorNames")) = { FGuid::NewGuid().ToString() };
	TestTrue(TEXT("AddActorsByName reports names that match no actor in the playback world"),
		AddByName.CallAndCaptureErrors().Contains(TEXT("No level actors match the supplied names")));
	TestEqual(TEXT("A failed AddActorsByName adds no binding"), RootMovieScene->GetBindings().Num(), BindingCount);

	const int32 TrackCount = RootMovieScene->GetTracks().Num();
	FScriptCall PasteTracks(Subsystem, TEXT("PasteTracksFromText"));
	PasteTracks.Param<FString>(TEXT("TextToImport")) = TEXT("not a Sequencer clipboard token");
	PasteTracks.Param<FMovieScenePasteTracksParams>(TEXT("PasteTracksParams")).Sequence = Fixture.Sequence.Get();
	const FString PasteError = PasteTracks.CallAndCaptureErrors();
	TestTrue(TEXT("A failed paste explains that nothing was pasted"), PasteError.Contains(TEXT("No tracks were pasted")));
	TestEqual(TEXT("A failed paste raises one error"), PasteTracks.GetErrorCount(), 1);
	TestEqual(TEXT("A failed paste adds no track"), RootMovieScene->GetTracks().Num(), TrackCount);

	FScriptCall PasteSections(Subsystem, TEXT("PasteSectionsFromText"));
	PasteSections.Param<FString>(TEXT("TextToImport")) = TEXT("not a Sequencer clipboard token");
	PasteSections.Param<FMovieScenePasteSectionsParams>(TEXT("PasteSectionsParams")).DecorationTargets.AddDefaulted_GetRef().Container =
		Fixture.Sequence->GetMovieScene();
	const FString SectionPasteError = PasteSections.CallAndCaptureErrors();
	TestFalse(TEXT("A movie scene is accepted as a decoration container of its own sequence"),
		SectionPasteError.Contains(TEXT("must belong to its level sequence")));
	TestTrue(TEXT("The paste into the movie scene container reaches the clipboard import"), SectionPasteError.Contains(TEXT("No sections were pasted")));
	TestEqual(TEXT("A failed paste into the movie scene container adds no track"), RootMovieScene->GetTracks().Num(), TrackCount);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorDiscardPreAnimatedStateTests,
	"AI.Sequencer.LevelSequenceEditorTools.DiscardPreAnimatedState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorDiscardPreAnimatedStateTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	ULevelSequenceEditorSubsystem* const Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}

	UWorld* const World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}
	const FEditorWorldDirtyGuard DirtyGuard(World);

	FFixtureOptions Options;
	Options.KeyedActorOwner = EKeyedActorOwner::Root;
	const FOpenSequenceFixture Fixture(Options);
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture.IsOpen()))
	{
		return false;
	}

	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequencer.Pin();
	const UMovieScene* const RootMovieScene = Fixture.Sequence->GetMovieScene();
	if (!TestEqual(TEXT("The root sequence binds only the keyed actor"), RootMovieScene->GetBindings().Num(), 1))
	{
		return false;
	}
	const FMovieSceneBindingProxy KeyedBinding(RootMovieScene->GetBindings()[0].GetObjectGuid(), Fixture.Sequence.Get());

	// A binding of a sequence outside the open hierarchy exists in its own sequence and fails only when it is resolved
	const TStrongObjectPtr<ULevelSequence> Unrelated(NewObject<ULevelSequence>(GetTransientPackage()));
	Unrelated->Initialize();
	const FMovieSceneBindingProxy UnrelatedBinding(Unrelated->GetMovieScene()->AddPossessable(TEXT("Unrelated"), AActor::StaticClass()), Unrelated.Get());

	Sequencer->SetLocalTimeDirectly(FFrameTime(RootMovieScene->GetTickResolution().AsFrameNumber(2.0)));
	Sequencer->ForceEvaluate();
	if (!TestNearlyEqual(TEXT("The keyed actor is animated"), Fixture.GetKeyedActorX(), KeyedUnitsPerSecond * 2.0, 0.5))
	{
		return false;
	}

	FScriptCall Discard(Subsystem, TEXT("DiscardPreAnimatedState"));
	Discard.Param<TArray<FMovieSceneBindingProxy>>(TEXT("Bindings")) = { KeyedBinding, UnrelatedBinding };
	TestTrue(TEXT("A binding outside the open hierarchy is reported")
		, Discard.CallAndCaptureErrors().Contains(TEXT("Unable to locate Sequence for InBinding")));
	Sequencer->RestorePreAnimatedState();
	TestNearlyEqual(TEXT("A failed call keeps the earlier binding's pre-animated state, so restoring returns the actor")
		, Fixture.GetKeyedActorX(), 0.0, 0.5);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorCreateSequenceTests,
	"AI.Sequencer.LevelSequenceEditorTools.ScriptErrors.CreateLevelSequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorCreateSequenceTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	const FString FolderPath = FString::Printf(TEXT("/Game/Automation/LevelSequenceEditorCreate/%s"), *FGuid::NewGuid().ToString());
	auto Create = [](const FString& PackagePath, const FString& AssetName, ULevelSequence*& OutSequence)
	{
		FScriptCall Call(GetLibrary(), TEXT("CreateLevelSequence"));
		Call.Param<FString>(TEXT("PackagePath")) = PackagePath;
		Call.Param<FString>(TEXT("AssetName")) = AssetName;
		const FString Errors = Call.CallAndCaptureErrors();
		OutSequence = Call.Param<ULevelSequence*>(TEXT("ReturnValue"));
		return Errors;
	};

	ULevelSequence* Created = nullptr;
	TestTrue(TEXT("A name that sanitization would change is refused"),
		Create(FolderPath, TEXT("Invalid Name"), Created).Contains(TEXT("sanitization")));
	TestNull(TEXT("A refused name creates no sequence"), Created);
	{
		const FScopedFolderDenial ReadOnlyFolder(IAssetTools::Get().GetWritableFolderPermissionList(), FolderPath);
		TestTrue(TEXT("A folder that is not writable is refused"),
			Create(FolderPath, TEXT("Denied"), Created).Contains(TEXT("is not writable")));
		TestNull(TEXT("A refused folder creates no sequence"), Created);
	}
	TestNull(TEXT("No asset is allocated for a refused folder"),
		FindObject<ULevelSequence>(nullptr, *(FolderPath + TEXT("/Denied.Denied"))));

	TestTrue(TEXT("An asset name containing a path separator is refused"),
		Create(FolderPath, TEXT("Sub/Shot"), Created).Contains(TEXT("is not a valid object name")));
	TestNull(TEXT("A refused object name creates no sequence"), Created);
	TestNull(TEXT("No package is allocated for a refused object name"), FindPackage(nullptr, *(FolderPath + TEXT("/Sub/Shot"))));

	TestTrue(TEXT("A path outside any mounted content root is refused"),
		Create(TEXT("NotAMountedRoot"), TEXT("Relative"), Created).Contains(TEXT("mounted content root")));
	TestNull(TEXT("A refused root creates no sequence"), Created);

	// A package that already holds an object of another name is still an existing asset location.
	TStrongObjectPtr<UPackage> ExistingPackage(CreatePackage(*(FolderPath + TEXT("/Occupied"))));
	TStrongObjectPtr<ULevelSequence> Occupant(NewObject<ULevelSequence>(ExistingPackage.Get(), TEXT("OtherName"), RF_Transient));
	TestTrue(TEXT("A package that already exists is refused"),
		Create(FolderPath, TEXT("Occupied"), Created).Contains(TEXT("already exists")));
	TestNull(TEXT("A refused existing package gets no new sequence"), Created);
	TestNull(TEXT("No second asset is added to the existing package"),
		FindObject<ULevelSequence>(ExistingPackage.Get(), TEXT("Occupied")));
	{
		const FScopedFolderDenial HiddenFolder(IAssetTools::Get().GetFolderPermissionList(), FolderPath);
		TestTrue(TEXT("A hidden folder is refused"),
			Create(FolderPath, TEXT("HiddenTarget"), Created).Contains(TEXT("is not writable")));
		TestNull(TEXT("A hidden folder gets no sequence"), Created);
		const FString OccupiedError = Create(FolderPath, TEXT("Occupied"), Created);
		TestTrue(TEXT("An existing package in a hidden folder gets the same refusal"), OccupiedError.Contains(TEXT("is not writable")));
		TestFalse(TEXT("A hidden folder does not reveal which packages exist"), OccupiedError.Contains(TEXT("already exists")));
	}
	TestNull(TEXT("No asset is allocated in a hidden folder"),
		FindObject<ULevelSequence>(nullptr, *(FolderPath + TEXT("/HiddenTarget.HiddenTarget"))));
	ExistingPackage->SetDirtyFlag(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorHiddenSequenceTests,
	"AI.Sequencer.LevelSequenceEditorTools.ScriptErrors.HiddenSequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorHiddenSequenceTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}
	FOpenSequenceFixture Fixture;
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture.IsOpen()))
	{
		return false;
	}

	const FScopedFolderDenial HiddenFolder(IAssetTools::Get().GetFolderPermissionList(), Fixture.FolderPath);
	const TStrongObjectPtr<UAsyncFunctionResultVoid> Opened(Subsystem->OpenLevelSequenceAsync(Fixture.Child.Get()));
	TestTrue(TEXT("OpenLevelSequenceAsync refuses a hidden sequence"),
		Opened->bIsComplete && Opened->Error.Contains(TEXT("hidden or read-only")));
	TestEqual(TEXT("The refused open leaves the root sequence open"),
		ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence(), Fixture.Sequence.Get());
	const TStrongObjectPtr<UAsyncFunctionResultVoid> Focused(Subsystem->FocusLevelSequenceAsync(Fixture.SubSection));
	TestTrue(TEXT("FocusLevelSequenceAsync refuses a hidden sub-sequence"),
		Focused->bIsComplete && Focused->Error.Contains(TEXT("hidden or read-only")));
	TestEqual(TEXT("Sequencer stays focused on the root sequence"),
		Fixture.Sequencer.Pin()->GetFocusedMovieSceneSequence(), static_cast<UMovieSceneSequence*>(Fixture.Sequence.Get()));

	FScriptCall Nodes(Subsystem, TEXT("GetOutlinerNodes"));
	TestTrue(TEXT("The outliner of a hidden root sequence is not listed"),
		Nodes.CallAndCaptureErrors().Contains(TEXT("hidden or read-only")));
	TestTrue(TEXT("No hidden outliner nodes are returned"),
		Nodes.Param<TArray<FLevelSequenceOutlinerNodeHandle>>(TEXT("ReturnValue")).IsEmpty());

	FScriptCall GetNetworkMask(Subsystem, TEXT("GetEmulatedNetworkMask"));
	TestTrue(TEXT("GetEmulatedNetworkMask refuses a hidden root sequence"),
		GetNetworkMask.CallAndCaptureErrors().Contains(TEXT("hidden or read-only")));

	FScriptCall SetNetworkMask(Subsystem, TEXT("SetEmulatedNetworkMask"));
	SetNetworkMask.Param<EMovieSceneServerClientMask>(TEXT("NetworkMask")) = EMovieSceneServerClientMask::Client;
	TestTrue(TEXT("SetEmulatedNetworkMask refuses a hidden root sequence"),
		SetNetworkMask.CallAndCaptureErrors().Contains(TEXT("hidden or read-only")));

	FScriptCall GetLimited(Subsystem, TEXT("IsViewportSelectionLimited"));
	TestTrue(TEXT("IsViewportSelectionLimited refuses a hidden root sequence"),
		GetLimited.CallAndCaptureErrors().Contains(TEXT("hidden or read-only")));

	FScriptCall SetLimited(Subsystem, TEXT("SetViewportSelectionLimited"));
	SetLimited.Param<bool>(TEXT("bLimited")) = true;
	TestTrue(TEXT("SetViewportSelectionLimited refuses a hidden root sequence"),
		SetLimited.CallAndCaptureErrors().Contains(TEXT("hidden or read-only")));

	FScriptCall Discard(Subsystem, TEXT("DiscardPreAnimatedState"));
	Discard.Param<TArray<FMovieSceneBindingProxy>>(TEXT("Bindings")) = { FMovieSceneBindingProxy(FGuid::NewGuid(), Fixture.Child.Get()) };
	TestTrue(TEXT("DiscardPreAnimatedState names the binding whose sequence is hidden by index"),
		Discard.CallAndCaptureErrors().Contains(TEXT("The level sequence of the binding at index 0 is hidden or read-only")));

	FScriptCall RefreshSections(Subsystem, TEXT("RefreshThumbnails"));
	RefreshSections.Param<TArray<UMovieSceneSection*>>(TEXT("Sections")) = { Fixture.SubSection };
	TestTrue(TEXT("RefreshThumbnails refuses a hidden root sequence"),
		RefreshSections.CallAndCaptureErrors().Contains(TEXT("hidden or read-only")));

	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequencer.Pin();
	const FFrameTime TimeBefore = Sequencer->GetGlobalTime().Time;
	const TStrongObjectPtr<UAsyncFunctionResultVoid> Played(Subsystem->PlayAsync());
	TestTrue(TEXT("PlayAsync refuses to drive a hidden sequence"), Played->bIsComplete && Played->Error.Contains(TEXT("hidden or read-only")));
	TestFalse(TEXT("A refused PlayAsync does not start playback"), ULevelSequenceEditorBlueprintLibrary::IsPlaying());
	const TStrongObjectPtr<UAsyncFunctionResultVoid> Moved(Subsystem->SetPlayheadFrameAsync(10));
	TestTrue(TEXT("SetPlayheadFrameAsync refuses to drive a hidden sequence"), Moved->bIsComplete && Moved->Error.Contains(TEXT("hidden or read-only")));
	const TStrongObjectPtr<UAsyncFunctionResultVoid> PlayedTo(Subsystem->PlayToFrameAsync(10, 1.0));
	TestTrue(TEXT("PlayToFrameAsync refuses to drive a hidden sequence"), PlayedTo->bIsComplete && PlayedTo->Error.Contains(TEXT("hidden or read-only")));
	TestEqual(TEXT("Refused playback tools leave the playhead in place"), Sequencer->GetGlobalTime().Time, TimeBefore);

	// A hidden sequence that is also read-only reports only that it is hidden.
	UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
	MovieScene->SetReadOnly(true);
	FScriptCall AddByName(Subsystem, TEXT("AddActorsByName"));
	AddByName.Param<TArray<FString>>(TEXT("ActorNames")) = { TEXT("Unused") };
	const FString HiddenWriteError = AddByName.CallAndCaptureErrors();
	MovieScene->SetReadOnly(false);
	TestTrue(TEXT("A write to a hidden read-only sequence reports the hidden state"), HiddenWriteError.Contains(TEXT("hidden or read-only in this editor")));
	TestFalse(TEXT("A write to a hidden read-only sequence does not reveal its read-only flag"), HiddenWriteError.Contains(TEXT("sequence is read-only")));

	// A sequence embedded in a hidden asset is governed by that asset.
	TStrongObjectPtr<ULevelSequence> Embedded(NewObject<ULevelSequence>(Fixture.Sequence.Get(), TEXT("Embedded")));
	Embedded->Initialize();
	const TStrongObjectPtr<UAsyncFunctionResultVoid> OpenedEmbedded(Subsystem->OpenLevelSequenceAsync(Embedded.Get()));
	TestTrue(TEXT("OpenLevelSequenceAsync refuses a sequence embedded in a hidden asset"),
		OpenedEmbedded->bIsComplete && OpenedEmbedded->Error.Contains(TEXT("hidden or read-only")));
	TestEqual(TEXT("The refused embedded open leaves the root sequence open"),
		ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence(), Fixture.Sequence.Get());

	TStrongObjectPtr<ULevelSequence> Unlisted(NewObject<ULevelSequence>(Fixture.Package.Get(), TEXT("Unlisted"), RF_Transactional));
	Unlisted->Initialize();
	TestFalse(TEXT("The unlisted sequence is not an asset"), Unlisted->IsAsset());
	const TStrongObjectPtr<UAsyncFunctionResultVoid> OpenedUnlisted(Subsystem->OpenLevelSequenceAsync(Unlisted.Get()));
	TestTrue(TEXT("OpenLevelSequenceAsync refuses a non-asset sequence in a hidden package"),
		OpenedUnlisted->bIsComplete && OpenedUnlisted->Error.Contains(TEXT("hidden or read-only")));
	TestEqual(TEXT("The refused unlisted open leaves the root sequence open"),
		ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence(), Fixture.Sequence.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorNetworkEmulationSubSequenceTests,
	"AI.Sequencer.LevelSequenceEditorTools.NetworkEmulation.ExcludesSubSequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorNetworkEmulationSubSequenceTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* const Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}

	FFixtureOptions Options;
	Options.KeyedActorOwner = EKeyedActorOwner::Child;
	const FOpenSequenceFixture Fixture(Options);
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture.IsOpen()))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequencer.Pin();
	const FResetEmulatedNetworkMaskOnExit ResetMaskOnExit;

	// The keyed actor moves linearly from X=0 at 0s to X=1200 at 4s, so 1 second in reads a quarter of that.
	Fixture.SubSection->SetNetworkMask(EMovieSceneServerClientMask::Server);
	const FFrameRate TickResolution = Fixture.Sequence->GetMovieScene()->GetTickResolution();
	Sequencer->SetLocalTimeDirectly(FFrameTime(TickResolution.AsFrameNumber(1.0)));

	Subsystem->SetEmulatedNetworkMask(EMovieSceneServerClientMask::Server);
	Sequencer->ForceEvaluate();
	TestEqual(TEXT("Emulating Server evaluates the Server-only sub-sequence"), Fixture.GetKeyedActorX(), KeyedUnitsPerSecond * 1.0);

	Subsystem->SetEmulatedNetworkMask(EMovieSceneServerClientMask::Client);
	Sequencer->ForceEvaluate();
	TestEqual(TEXT("Emulating Client excludes the Server-only sub-sequence"), Fixture.GetKeyedActorX(), 0.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorNetworkEmulationAsyncTests,
	"AI.Sequencer.LevelSequenceEditorTools.NetworkEmulation.Async",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorNetworkEmulationAsyncTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}

	TSharedRef<FOpenSequenceFixture> Fixture = MakeShared<FOpenSequenceFixture>();
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture->IsOpen()))
	{
		return false;
	}

	const TStrongObjectPtr<UAsyncFunctionResultVoid> NoneResult(Subsystem->SetEmulatedNetworkMaskAsync(EMovieSceneServerClientMask::None));
	TestTrue(TEXT("SetEmulatedNetworkMaskAsync fails immediately on None"),
		NoneResult->bIsComplete && NoneResult->Error.Contains(TEXT("cannot set the emulation mask to None")));

	UAsyncFunctionResultVoid* Result = Subsystem->SetEmulatedNetworkMaskAsync(EMovieSceneServerClientMask::Server);
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckAsyncResult>(this, Result,
		[this, Fixture, Subsystem](UAsyncFunctionResultVoid& Completed)
		{
			TestTrue(TEXT("SetEmulatedNetworkMaskAsync succeeds"), Completed.Error.IsEmpty());
			TestTrue(TEXT("SetEmulatedNetworkMaskAsync sets Server"), Subsystem->GetEmulatedNetworkMask() == EMovieSceneServerClientMask::Server);
			Subsystem->SetEmulatedNetworkMask(EMovieSceneServerClientMask::All);
		}));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorReadOnlySequenceTests,
	"AI.Sequencer.LevelSequenceEditorTools.ScriptErrors.ReadOnlySequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorReadOnlySequenceTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem) || !TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}
	const FEditorWorldDirtyGuard DirtyGuard(World);
	AActor* Actor = World->SpawnActor<AActor>();
	ON_SCOPE_EXIT
	{
		if (Actor)
		{
			World->DestroyActor(Actor);
		}
	};
	FOpenSequenceFixture Fixture;
	if (!TestNotNull(TEXT("Actor"), Actor) || !TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture.IsOpen()))
	{
		return false;
	}

	UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
	const int32 BindingCount = static_cast<const UMovieScene*>(MovieScene)->GetBindings().Num();
	MovieScene->SetReadOnly(true);
	FScriptCall AddActors(Subsystem, TEXT("AddActors"));
	AddActors.Param<TArray<AActor*>>(TEXT("Actors")) = { Actor };
	const FString AddError = AddActors.CallAndCaptureErrors();
	FScriptCall CreateCamera(Subsystem, TEXT("CreateCameraBinding"));
	CreateCamera.Param<bool>(TEXT("bSpawnable")) = false;
	const FString CameraError = CreateCamera.CallAndCaptureErrors();
	FScriptCall AddSpawnable(Subsystem, TEXT("AddSpawnableFromClass"));
	AddSpawnable.Param<UMovieSceneSequence*>(TEXT("Sequence")) = Fixture.Sequence.Get();
	AddSpawnable.Param<UClass*>(TEXT("ClassToSpawn")) = ACameraActor::StaticClass();
	const FString SpawnableError = AddSpawnable.CallAndCaptureErrors();
	FScriptCall SortAll(Subsystem, TEXT("SortAllNodes"));
	const FString SortAllError = SortAll.CallAndCaptureErrors();
	FScriptCall SortByStartTime(Subsystem, TEXT("SortNodesByStartTime"));
	const FString SortByStartTimeError = SortByStartTime.CallAndCaptureErrors();
	FScriptCall Reorder(Subsystem, TEXT("ReorderNodes"));
	const FString ReorderError = Reorder.CallAndCaptureErrors();
	MovieScene->SetReadOnly(false);
	TestTrue(TEXT("AddSpawnableFromClass refuses a read-only sequence"), SpawnableError.Contains(TEXT("read-only")));
	TestFalse(TEXT("A refused AddSpawnableFromClass returns no binding"), AddSpawnable.Param<FMovieSceneBindingProxy>(TEXT("ReturnValue")).BindingID.IsValid());

	TestTrue(TEXT("AddActors refuses a read-only sequence"), AddError.Contains(TEXT("read-only")));
	TestTrue(TEXT("A refused AddActors returns no binding"), AddActors.Param<TArray<FMovieSceneBindingProxy>>(TEXT("ReturnValue")).IsEmpty());
	TestTrue(TEXT("CreateCameraBinding refuses a read-only sequence"), CameraError.Contains(TEXT("read-only")));
	TestFalse(TEXT("A refused CreateCameraBinding returns no binding"), CreateCamera.Param<FMovieSceneBindingProxy>(TEXT("ReturnValue")).BindingID.IsValid());
	TestEqual(TEXT("Refused binding writes add no binding"), static_cast<const UMovieScene*>(MovieScene)->GetBindings().Num(), BindingCount);

	TestTrue(TEXT("SortAllNodes refuses a read-only sequence"), SortAllError.Contains(TEXT("read-only")));
	TestTrue(TEXT("SortNodesByStartTime refuses a read-only sequence"), SortByStartTimeError.Contains(TEXT("read-only")));
	TestTrue(TEXT("ReorderNodes refuses a read-only sequence"), ReorderError.Contains(TEXT("read-only")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorForeignSubSectionTests,
	"AI.Sequencer.LevelSequenceEditorTools.ScriptErrors.ForeignSubSection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorForeignSubSectionTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}
	FOpenSequenceFixture Fixture;
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture.IsOpen()))
	{
		return false;
	}

	// A sub-section of a sequence that is not open in Sequencer cannot be focused.
	TStrongObjectPtr<ULevelSequence> Unrelated(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	Unrelated->Initialize();
	TStrongObjectPtr<ULevelSequence> UnrelatedChild(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	UnrelatedChild->Initialize();
	UMovieSceneSubTrack* UnrelatedTrack = Unrelated->GetMovieScene()->AddTrack<UMovieSceneSubTrack>();
	UMovieSceneSubSection* UnrelatedSection = UnrelatedTrack
		? UnrelatedTrack->AddSequence(UnrelatedChild.Get(), FFrameNumber(0), Unrelated->GetMovieScene()->GetTickResolution().AsFrameNumber(1.0).Value)
		: nullptr;
	if (!TestNotNull(TEXT("Unrelated sub-section"), UnrelatedSection))
	{
		return false;
	}
	const TStrongObjectPtr<UAsyncFunctionResultVoid> Focused(Subsystem->FocusLevelSequenceAsync(UnrelatedSection));
	TestTrue(TEXT("FocusLevelSequenceAsync refuses a sub-section outside the open hierarchy"),
		Focused->bIsComplete && Focused->Error.Contains(TEXT("not part of the sequence hierarchy")));
	TestEqual(TEXT("A refused focus leaves the root sequence focused"),
		Fixture.Sequencer.Pin()->GetFocusedMovieSceneSequence(), static_cast<UMovieSceneSequence*>(Fixture.Sequence.Get()));
	return true;
}

namespace UE::LevelSequenceEditor::Tests
{
	struct FFocusChangeState
	{
		TUniquePtr<FOpenSequenceFixture> Fixture;
		TStrongObjectPtr<UAsyncFunctionResultVoid> Playhead;
		TStrongObjectPtr<UAsyncFunctionResultVoid> Playback;
		double Deadline = FPlatformTime::Seconds() + 10.0;
	};

	class FCheckFocusChange final : public IAutomationLatentCommand
	{
	public:
		FCheckFocusChange(FAutomationTestBase* InTest, TSharedRef<FFocusChangeState> InState)
			: Test(InTest), State(MoveTemp(InState))
		{
		}

		virtual bool Update() override
		{
			const bool bTimedOut = FPlatformTime::Seconds() >= State->Deadline;
			if (!bTimedOut && (!State->Playhead->bIsComplete || !State->Playback->bIsComplete))
			{
				return false;
			}
			Test->TestFalse(TEXT("Both operations finish within ten seconds"), bTimedOut);
			Test->TestTrue(TEXT("SetPlayheadFrameAsync fails when focus changes before the playhead moves"),
				State->Playhead->Error.Contains(TEXT("focused sequence changed before the playhead could move")));
			Test->TestTrue(TEXT("PlayToFrameAsync fails when focus changes before playback completes"),
				State->Playback->Error.Contains(TEXT("focused sequence changed before playback completed")));
			Test->TestFalse(TEXT("PlayToFrameAsync pauses playback when it fails"), ULevelSequenceEditorBlueprintLibrary::IsPlaying());
			State->Fixture.Reset();
			return true;
		}

	private:
		FAutomationTestBase* Test;
		TSharedRef<FFocusChangeState> State;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorAsyncFocusChangeTests,
	"AI.Sequencer.LevelSequenceEditorTools.ScriptErrors.AsyncFocusChange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorAsyncFocusChangeTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}

	TSharedRef<FFocusChangeState> State = MakeShared<FFocusChangeState>();
	State->Fixture = MakeUnique<FOpenSequenceFixture>();
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), State->Fixture->IsOpen()))
	{
		return false;
	}

	State->Playhead.Reset(Subsystem->SetPlayheadFrameAsync(10));
	State->Playback.Reset(Subsystem->PlayToFrameAsync(60, 10.0));
	TestFalse(TEXT("SetPlayheadFrameAsync waits for a world tick"), State->Playhead->bIsComplete);
	TestFalse(TEXT("PlayToFrameAsync waits for a world tick"), State->Playback->bIsComplete);

	{
		const TSharedPtr<ISequencer> Sequencer = State->Fixture->Sequencer.Pin();
		Sequencer->FocusSequenceInstance(*State->Fixture->SubSection);
		TestEqual(TEXT("Sequencer focuses the sub-sequence"),
			Sequencer->GetFocusedMovieSceneSequence(), static_cast<UMovieSceneSequence*>(State->Fixture->Child.Get()));
	}

	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckFocusChange>(this, State));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorPlayToFocusedFrameTests,
	"AI.Sequencer.LevelSequenceEditorTools.PlayToFrame.FocusedSubSequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorPlayToFocusedFrameTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}

	FFixtureOptions Options;
	Options.SubSectionStartSeconds = 1.0;
	Options.ChildTickResolution = FFrameRate(60000, 1);
	Options.KeyedActorOwner = EKeyedActorOwner::Child;
	TSharedRef<FOpenSequenceFixture> Fixture = MakeShared<FOpenSequenceFixture>(Options);
	const TSharedPtr<ISequencer> Sequencer = Fixture->Sequencer.Pin();
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture->IsOpen()))
	{
		return false;
	}
	Sequencer->FocusSequenceInstance(*Fixture->SubSection);
	if (!TestEqual(TEXT("Sequencer focuses the offset sub-sequence"),
		Sequencer->GetFocusedMovieSceneSequence(), static_cast<UMovieSceneSequence*>(Fixture->Child.Get())))
	{
		return false;
	}
	Sequencer->SetLocalTimeDirectly(FFrameTime(0));

	// Local frame 10 at 30 fps is a third of a second into the sub-sequence, where the keys put the actor at X=100.
	const int32 TargetFrame = 10;
	const double ExpectedX = KeyedUnitsPerSecond * TargetFrame / 30.0;
	UAsyncFunctionResultVoid* Result = Subsystem->PlayToFrameAsync(TargetFrame, 10.0);
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckAsyncResult>(this, Result,
		[this, Fixture, TargetFrame, ExpectedX](UAsyncFunctionResultVoid& Completed)
		{
			const TSharedPtr<ISequencer> PinnedSequencer = Fixture->Sequencer.Pin();
			TestTrue(TEXT("Playing to a local frame of an offset sub-sequence succeeds"), Completed.Error.IsEmpty());
			TestFalse(TEXT("Playback is stopped"), ULevelSequenceEditorBlueprintLibrary::IsPlaying());
			if (TestTrue(TEXT("Sequencer is still open"), PinnedSequencer.IsValid()))
			{
				TestEqual(TEXT("Playback stops at the requested local frame"), GetLocalDisplayFrame(*PinnedSequencer), TargetFrame);
			}
			TestNearlyEqual(TEXT("The actor is posed as keyed at the requested local frame"), Fixture->GetKeyedActorX(), ExpectedX, 0.5);
		}));
	return true;
}

namespace UE::LevelSequenceEditor::Tests
{
	/** One way a PlayToFrameAsync call toward a distant frame is cut short. */
	struct FPlayToAbortScenario
	{
		FString Name;
		double TimeoutSeconds = 10.0;
		bool bLoop = false;
		TFunction<void(UAsyncFunctionResultVoid&, FOpenSequenceFixture&)> Interrupt;
		FString ExpectedError;
	};

	/**
	 * Runs one scenario at a time, since opening a fixture closes any other level sequence: starts the playback,
	 * interrupts it, then checks that the result reports the reason and that playback is left paused.
	 */
	class FRunPlayToAbortScenario final : public IAutomationLatentCommand
	{
	public:
		FRunPlayToAbortScenario(FAutomationTestBase* InTest, FPlayToAbortScenario InScenario)
			: Test(InTest)
			, Scenario(MoveTemp(InScenario))
		{
		}

		virtual bool Update() override
		{
			if (!Fixture)
			{
				return Start();
			}
			const bool bTimedOut = FPlatformTime::Seconds() >= Deadline;
			if (!bTimedOut && !Result->bIsComplete)
			{
				return false;
			}
			Test->TestFalse(*FString::Printf(TEXT("The %s case finishes within ten seconds"), *Scenario.Name), bTimedOut);
			Test->TestTrue(*FString::Printf(TEXT("The %s case reports why it failed"), *Scenario.Name), Result->Error.Contains(Scenario.ExpectedError));
			Test->TestFalse(*FString::Printf(TEXT("The %s case leaves playback paused"), *Scenario.Name), ULevelSequenceEditorBlueprintLibrary::IsPlaying());
			if (const TSharedPtr<ISequencer> Sequencer = Fixture->Sequencer.Pin())
			{
				// The paused pose must match the keyed motion at the time playback stopped.
				const double StoppedSeconds = Sequencer->GetLocalTime().AsSeconds();
				Test->TestNearlyEqual(*FString::Printf(TEXT("The %s case leaves the actor posed at the paused time"), *Scenario.Name),
					Fixture->GetKeyedActorX(), KeyedUnitsPerSecond * StoppedSeconds, 1.0);
				Test->TestTrue(*FString::Printf(TEXT("The %s case stops before the requested frame"), *Scenario.Name),
					GetLocalDisplayFrame(*Sequencer) < TargetFrame);
			}
			GetLevelSequenceEditorSettings()->SetLoopMode(PreviousLoopMode);
			Fixture.Reset();
			return true;
		}

	private:
		bool Start()
		{
			FFixtureOptions Options;
			Options.KeyedActorOwner = EKeyedActorOwner::Root;
			Fixture = MakeUnique<FOpenSequenceFixture>(Options);
			if (!Test->TestTrue(*FString::Printf(TEXT("The fixture sequence is open for the %s case"), *Scenario.Name), Fixture->IsOpen()))
			{
				Fixture.Reset();
				return true;
			}
			PreviousLoopMode = GetLevelSequenceEditorSettings()->GetLoopMode();
			GetLevelSequenceEditorSettings()->SetLoopMode(Scenario.bLoop ? ESequencerLoopMode::SLM_Loop : ESequencerLoopMode::SLM_NoLoop);
			// The fixture plays four seconds at 30 fps; in loop mode the range wraps before this frame, so only the deadline ends the wait.
			TargetFrame = Scenario.bLoop ? 1000 : 100;
			Result.Reset(GetSubsystem()->PlayToFrameAsync(TargetFrame, Scenario.TimeoutSeconds));
			Test->TestFalse(*FString::Printf(TEXT("The %s case is still waiting"), *Scenario.Name), Result->bIsComplete);
			Scenario.Interrupt(*Result, *Fixture);
			Deadline = FPlatformTime::Seconds() + 10.0;
			return false;
		}

		FAutomationTestBase* Test;
		FPlayToAbortScenario Scenario;
		TUniquePtr<FOpenSequenceFixture> Fixture;
		TStrongObjectPtr<UAsyncFunctionResultVoid> Result;
		ESequencerLoopMode PreviousLoopMode = ESequencerLoopMode::SLM_NoLoop;
		int32 TargetFrame = 0;
		double Deadline = 0.0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorPlayToAbortTests,
	"AI.Sequencer.LevelSequenceEditorTools.PlayToFrame.Aborts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorPlayToAbortTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), GetSubsystem()))
	{
		return false;
	}

	TArray<FPlayToAbortScenario> Scenarios;
	{
		FPlayToAbortScenario& Canceled = Scenarios.AddDefaulted_GetRef();
		Canceled.Name = TEXT("canceled tool call");
		Canceled.ExpectedError = TEXT("canceled");
		Canceled.Interrupt = [](UAsyncFunctionResultVoid& Result, FOpenSequenceFixture&)
		{
			UE::AsyncFunctionResult::FCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
			UE::AsyncFunctionResult::FAsyncFunctionResultContext Context;
			Context.CancellationToken = Source;
			Result.SetToolCallContext(MoveTemp(Context));
			Source->Cancel();
		};
	}
	{
		FPlayToAbortScenario& Looping = Scenarios.AddDefaulted_GetRef();
		Looping.Name = TEXT("deadline in loop mode");
		Looping.TimeoutSeconds = 0.25;
		Looping.bLoop = true;
		Looping.ExpectedError = TEXT("before the timeout");
		Looping.Interrupt = [](UAsyncFunctionResultVoid&, FOpenSequenceFixture&) {};
	}
	{
		FPlayToAbortScenario& Stopped = Scenarios.AddDefaulted_GetRef();
		Stopped.Name = TEXT("playback stopped elsewhere");
		Stopped.ExpectedError = TEXT("Playback stopped at frame");
		Stopped.Interrupt = [](UAsyncFunctionResultVoid&, FOpenSequenceFixture& Fixture)
		{
			Fixture.Sequencer.Pin()->Pause();
		};
	}
	{
		FPlayToAbortScenario& Closed = Scenarios.AddDefaulted_GetRef();
		Closed.Name = TEXT("Sequencer closed");
		Closed.ExpectedError = TEXT("focused sequence changed");
		Closed.Interrupt = [](UAsyncFunctionResultVoid&, FOpenSequenceFixture& Fixture)
		{
			ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
			Fixture.bOpened = false;
		};
	}
	for (FPlayToAbortScenario& Scenario : Scenarios)
	{
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FRunPlayToAbortScenario>(this, MoveTemp(Scenario)));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSetPlayheadRootTimeTests,
	"AI.Sequencer.LevelSequenceEditorTools.SetPlayheadFrame.RootTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorSetPlayheadRootTimeTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}

	// The playhead frame is root time even while an offset sub-sequence with its own tick resolution is focused.
	FFixtureOptions Options;
	Options.SubSectionStartSeconds = 1.0;
	Options.ChildTickResolution = FFrameRate(60000, 1);
	Options.KeyedActorOwner = EKeyedActorOwner::Child;
	TSharedRef<FOpenSequenceFixture> Fixture = MakeShared<FOpenSequenceFixture>(Options);
	const TSharedPtr<ISequencer> Sequencer = Fixture->Sequencer.Pin();
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture->IsOpen()))
	{
		return false;
	}
	Sequencer->FocusSequenceInstance(*Fixture->SubSection);

	// Root frame 45 at 30 fps is 1.5 seconds, half a second into the sub-sequence.
	const int32 RootFrame = 45;
	const int32 ExpectedLocalFrame = 15;
	const double ExpectedX = KeyedUnitsPerSecond * 0.5;
	UAsyncFunctionResultVoid* Result = Subsystem->SetPlayheadFrameAsync(RootFrame);
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckAsyncResult>(this, Result,
		[this, Fixture, RootFrame, ExpectedLocalFrame, ExpectedX](UAsyncFunctionResultVoid& Completed)
		{
			TestTrue(TEXT("Moving the playhead while a sub-sequence is focused succeeds"), Completed.Error.IsEmpty());
			const TSharedPtr<ISequencer> PinnedSequencer = Fixture->Sequencer.Pin();
			if (TestTrue(TEXT("Sequencer is still open"), PinnedSequencer.IsValid()))
			{
				const FQualifiedFrameTime GlobalTime = PinnedSequencer->GetGlobalTime();
				TestEqual(TEXT("The global playhead is at the requested root frame"),
					ConvertFrameTime(GlobalTime.Time, GlobalTime.Rate, PinnedSequencer->GetRootDisplayRate()).RoundToFrame().Value, RootFrame);
				TestEqual(TEXT("The focused sub-sequence is at the matching local frame"), GetLocalDisplayFrame(*PinnedSequencer), ExpectedLocalFrame);
			}
			TestNearlyEqual(TEXT("The actor is posed as keyed at that time"), Fixture->GetKeyedActorX(), ExpectedX, 0.5);
		}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorFocusHiddenParentTests,
	"AI.Sequencer.LevelSequenceEditorTools.ScriptErrors.FocusHiddenParent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorFocusHiddenParentTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}

	// Root and leaf sequences live in a visible folder; the intermediate sequence between them lives in a hidden one.
	const FString Root = FString::Printf(TEXT("/Game/Automation/LevelSequenceEditorFocusParent/%s"), *FGuid::NewGuid().ToString());
	const FString VisibleFolder = Root + TEXT("/Visible");
	const FString HiddenFolder = Root + TEXT("/Hidden");
	auto MakeSequence = [](const FString& Folder, const TCHAR* Name, TStrongObjectPtr<UPackage>& OutPackage)
	{
		OutPackage.Reset(CreatePackage(*(Folder / Name)));
		ULevelSequence* NewSequence = NewObject<ULevelSequence>(OutPackage.Get(), Name, RF_Public | RF_Standalone | RF_Transactional);
		NewSequence->Initialize();
		NewSequence->GetMovieScene()->SetPlaybackRange(FFrameNumber(0), NewSequence->GetMovieScene()->GetTickResolution().AsFrameNumber(4.0).Value);
		return TStrongObjectPtr<ULevelSequence>(NewSequence);
	};
	TStrongObjectPtr<UPackage> RootPackage, MiddlePackage, LeafPackage;
	TStrongObjectPtr<ULevelSequence> RootSequence = MakeSequence(VisibleFolder, TEXT("Root"), RootPackage);
	TStrongObjectPtr<ULevelSequence> MiddleSequence = MakeSequence(HiddenFolder, TEXT("Middle"), MiddlePackage);
	TStrongObjectPtr<ULevelSequence> LeafSequence = MakeSequence(VisibleFolder, TEXT("Leaf"), LeafPackage);
	auto AddSubSection = [](ULevelSequence& Parent, ULevelSequence& Child)
	{
		UMovieScene* MovieScene = Parent.GetMovieScene();
		UMovieSceneSubTrack* Track = MovieScene->AddTrack<UMovieSceneSubTrack>();
		return Track ? Track->AddSequence(&Child, FFrameNumber(0), MovieScene->GetTickResolution().AsFrameNumber(4.0).Value) : nullptr;
	};
	UMovieSceneSubSection* MiddleSection = AddSubSection(*RootSequence, *MiddleSequence);
	UMovieSceneSubSection* LeafSection = AddSubSection(*MiddleSequence, *LeafSequence);
	ON_SCOPE_EXIT
	{
		ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
		for (const TStrongObjectPtr<ULevelSequence>& Sequence : { RootSequence, MiddleSequence, LeafSequence })
		{
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Sequence->GetOutermost()->SetDirtyFlag(false);
		}
	};
	if (!TestNotNull(TEXT("Middle sub-section"), MiddleSection) || !TestNotNull(TEXT("Leaf sub-section"), LeafSection)
		|| !TestTrue(TEXT("The root sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(RootSequence.Get())))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	if (!TestTrue(TEXT("Sequencer is open"), Sequencer.IsValid()))
	{
		return false;
	}
	Sequencer->FocusSequenceInstance(*MiddleSection);
	Sequencer->FocusSequenceInstance(*LeafSection);
	if (!TestEqual(TEXT("Sequencer focuses the leaf sequence"),
		Sequencer->GetFocusedMovieSceneSequence(), static_cast<UMovieSceneSequence*>(LeafSequence.Get())))
	{
		return false;
	}

	const FScopedFolderDenial Hidden(IAssetTools::Get().GetFolderPermissionList(), HiddenFolder);
	const TStrongObjectPtr<UAsyncFunctionResultVoid> Result(Subsystem->FocusParentSequenceAsync());
	TestTrue(TEXT("FocusParentSequenceAsync refuses to focus a hidden parent"),
		Result->bIsComplete && Result->Error.Contains(TEXT("hidden or read-only")));
	TestEqual(TEXT("A refused focus leaves the leaf sequence focused"),
		Sequencer->GetFocusedMovieSceneSequence(), static_cast<UMovieSceneSequence*>(LeafSequence.Get()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorBindingEditTests,
	"AI.Sequencer.LevelSequenceEditorTools.BindingEdits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorBindingEditTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem) || !TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}

	const FEditorWorldDirtyGuard DirtyGuard(World);
	AActor* First = World->SpawnActor<AActor>();
	AActor* Second = World->SpawnActor<AActor>();
	ON_SCOPE_EXIT
	{
		for (AActor* Actor : { First, Second })
		{
			if (Actor)
			{
				World->DestroyActor(Actor);
			}
		}
	};
	if (!TestNotNull(TEXT("First actor"), First) || !TestNotNull(TEXT("Second actor"), Second))
	{
		return false;
	}

	FOpenSequenceFixture Fixture;
	const TSharedPtr<ISequencer> Sequencer = Fixture.Sequencer.Pin();
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture.IsOpen()))
	{
		return false;
	}
	const TArray<FMovieSceneBindingProxy> Bindings = Subsystem->AddActors({ First });
	if (!TestEqual(TEXT("One binding is added"), Bindings.Num(), 1))
	{
		return false;
	}
	const FMovieSceneBindingProxy Binding = Bindings[0];

	auto GetBoundActors = [&Sequencer, &Binding]()
	{
		Sequencer->ForceEvaluate();
		TSet<const UObject*> BoundObjects;
		for (const TWeakObjectPtr<>& BoundObject : Sequencer->FindObjectsInCurrentSequence(Binding.BindingID))
		{
			BoundObjects.Add(BoundObject.Get());
		}
		return BoundObjects;
	};
	auto HasExactly = [](const TSet<const UObject*>& Actual, const TSet<const UObject*>& Expected)
	{
		return Actual.Num() == Expected.Num() && Actual.Includes(Expected);
	};

	Subsystem->AddActorsToBinding({ Second }, Binding);
	TestTrue(TEXT("AddActorsToBinding binds both actors"), HasExactly(GetBoundActors(), { First, Second }));
	Subsystem->RemoveActorsFromBinding({ First }, Binding);
	TestTrue(TEXT("RemoveActorsFromBinding unbinds only the given actor"), HasExactly(GetBoundActors(), { Second }));
	Subsystem->ReplaceBindingWithActors({ First }, Binding);
	TestTrue(TEXT("ReplaceBindingWithActors swaps the bound actors"), HasExactly(GetBoundActors(), { First }));

	UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
	MovieScene->SetReadOnly(true);
	{
		FScriptCall AddToReadOnly(Subsystem, TEXT("AddActorsToBinding"));
		AddToReadOnly.Param<TArray<AActor*>>(TEXT("Actors")) = { Second };
		AddToReadOnly.Param<FMovieSceneBindingProxy>(TEXT("ObjectBinding")) = Binding;
		TestTrue(TEXT("Binding edits refuse a read-only sequence"), AddToReadOnly.CallAndCaptureErrors().Contains(TEXT("read-only")));
	}
	MovieScene->SetReadOnly(false);
	TestTrue(TEXT("A refused edit leaves the binding unchanged"), HasExactly(GetBoundActors(), { First }));

	// The edit would land in the binding's own sequence, so a binding of another sequence is refused.
	const FGuid ForeignGuid = Fixture.Child->GetMovieScene()->AddPossessable(TEXT("ForeignBinding"), AActor::StaticClass());
	{
		FScriptCall AddToForeign(Subsystem, TEXT("AddActorsToBinding"));
		AddToForeign.Param<TArray<AActor*>>(TEXT("Actors")) = { Second };
		AddToForeign.Param<FMovieSceneBindingProxy>(TEXT("ObjectBinding")) = FMovieSceneBindingProxy(ForeignGuid, Fixture.Child.Get());
		TestTrue(TEXT("Binding edits refuse a binding of another sequence"),
			AddToForeign.CallAndCaptureErrors().Contains(TEXT("must be a possessable in the focused level sequence")));
		TestEqual(TEXT("A refused edit binds nothing in the other sequence"),
			Fixture.Child->GetBindingReferences()->GetReferences(ForeignGuid).Num(), 0);
	}
	const FMovieSceneBindingProxy Spawnable = Subsystem->CreateCameraBinding(true);
	if (TestTrue(TEXT("Spawnable camera binding created"), Spawnable.BindingID.IsValid()))
	{
		FScriptCall AddToSpawnable(Subsystem, TEXT("AddActorsToBinding"));
		AddToSpawnable.Param<TArray<AActor*>>(TEXT("Actors")) = { Second };
		AddToSpawnable.Param<FMovieSceneBindingProxy>(TEXT("ObjectBinding")) = Spawnable;
		TestTrue(TEXT("Actor edits refuse a binding that is not a possessable"),
			AddToSpawnable.CallAndCaptureErrors().Contains(TEXT("possessable binding")));
		TestTrue(TEXT("The spawnable binding stays a spawnable"),
			Subsystem->GetCustomBindingType(Spawnable).Get() == UMovieSceneSpawnableActorBinding::StaticClass());
		Sequencer->ForceEvaluate();
		TestFalse(TEXT("A refused edit does not bind the actor to the spawnable"),
			Sequencer->FindObjectsInCurrentSequence(Spawnable.BindingID).ContainsByPredicate(
				[Second](const TWeakObjectPtr<>& Object) { return Object.Get() == Second; }));
	}

	Subsystem->RemoveAllBindings(Binding);
	TestTrue(TEXT("RemoveAllBindings unbinds every actor"), GetBoundActors().IsEmpty());
	TestNotNull(TEXT("RemoveAllBindings keeps the binding"), MovieScene->FindBinding(Binding.BindingID));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorToolsToHideTests,
	"AI.Sequencer.LevelSequenceEditorTools.ToolsToHide",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorToolsToHideTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;
	ULevelSequenceEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem))
	{
		return false;
	}

	TStrongObjectPtr<ULevelSequenceEditorTestPermissionProvider> Provider(NewObject<ULevelSequenceEditorTestPermissionProvider>());
	const TScriptInterface<IToolsetPermissionProvider> ProviderInterface(Provider.Get());
	TestTrue(TEXT("An unrestricted host sees every tool"), IToolsetProvider::Execute_GetToolsToHide(Subsystem, ProviderInterface).IsEmpty());

	Provider->bRestricted = true;
	const TArray<FName> Hidden = IToolsetProvider::Execute_GetToolsToHide(Subsystem, ProviderInterface);
	TestEqual(TEXT("A restricted host hides the template and spawnable tools"), Hidden.Num(), 3);
	for (const FName Name : { FName(TEXT("ChangeActorTemplateClass")), FName(TEXT("AddSpawnableFromClass")), FName(TEXT("AddSpawnableFromInstance")) })
	{
		TestTrue(FString::Printf(TEXT("A restricted host hides %s"), *Name.ToString()), Hidden.Contains(Name));
		TestNotNull(FString::Printf(TEXT("%s names a subsystem function"), *Name.ToString()), Subsystem->FindFunction(Name));
	}
	return true;
}

#endif
