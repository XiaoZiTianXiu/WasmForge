// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorBlueprintLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "GameFramework/Actor.h"
#include "HAL/UnrealMemory.h"
#include "IAssetTools.h"
#include "ISequencer.h"
#include "Internationalization/Text.h"
#include "LevelSequence.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneFolder.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "SequencerCurveEditorObject.h"
#include "Templates/SharedPointer.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::LevelSequenceEditor::Tests
{
	/**
	 * One reflected call to a UFUNCTION, made through ProcessEvent so it runs inside a script frame the way
	 * Python runs it. Script errors raised during the call are captured instead of being reported to other
	 * listeners.
	 */
	class FSelectionScriptCall
	{
	public:
		FSelectionScriptCall(UObject* InTarget, FName FunctionName)
			: Target(InTarget)
			, Function(InTarget->FindFunctionChecked(FunctionName))
		{
			// InitializeStruct and DestroyStruct cover the aligned structure size, which can exceed ParmsSize.
			Params = static_cast<uint8*>(FMemory::Malloc(FMath::Max<int32>(Function->GetStructureSize(), 1), Function->GetMinAlignment()));
			Function->InitializeStruct(Params);
		}

		~FSelectionScriptCall()
		{
			Function->DestroyStruct(Params);
			FMemory::Free(Params);
		}

		FSelectionScriptCall(const FSelectionScriptCall&) = delete;
		FSelectionScriptCall& operator=(const FSelectionScriptCall&) = delete;

		/** The storage of the named parameter; ValueType must match the property's C++ type. */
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

	template<typename ValueType>
	FString CallLibraryFunction(FName FunctionName, FName ParamName, const ValueType& Value)
	{
		FSelectionScriptCall Call(ULevelSequenceEditorBlueprintLibrary::StaticClass()->GetDefaultObject(), FunctionName);
		Call.Param<ValueType>(ParamName) = Value;
		return Call.CallAndCaptureErrors();
	}

	/** A movie scene with a binding carrying a transform track, a second float track, and a root folder. */
	struct FSelectionSequence
	{
		explicit FSelectionSequence(const TCHAR* Name)
		{
			const FString PackagePath = FString::Printf(TEXT("/Game/Automation/LevelSequenceEditorSelection/%s_%s"), Name, *FGuid::NewGuid().ToString());
			Package.Reset(CreatePackage(*PackagePath));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();

			UMovieScene* MovieScene = Sequence->GetMovieScene();
			BindingID = MovieScene->AddPossessable(TEXT("Binding"), AActor::StaticClass());
			TransformTrack = MovieScene->AddTrack<UMovieScene3DTransformTrack>(BindingID);
			TransformSection = Cast<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
			TransformTrack->AddSection(*TransformSection);

			FloatTrack = MovieScene->AddTrack<UMovieSceneFloatTrack>();
			FloatSection = FloatTrack->CreateNewSection();
			FloatTrack->AddSection(*FloatSection);

			Folder = NewObject<UMovieSceneFolder>(MovieScene, NAME_None, RF_Transactional);
			Folder->SetFolderName(TEXT("Folder"));
			MovieScene->AddRootFolder(Folder);

			Package->SetDirtyFlag(false);
		}

		~FSelectionSequence()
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
		UMovieScene3DTransformTrack* TransformTrack = nullptr;
		UMovieScene3DTransformSection* TransformSection = nullptr;
		UMovieSceneFloatTrack* FloatTrack = nullptr;
		UMovieSceneSection* FloatSection = nullptr;
		UMovieSceneFolder* Folder = nullptr;
	};

	/** The names of the channels in Channels, for comparing selections independent of order. */
	TSet<FName> GetChannelNames(const TArray<FSequencerChannelProxy>& Channels)
	{
		TSet<FName> Names;
		for (const FSequencerChannelProxy& Channel : Channels)
		{
			Names.Add(Channel.ChannelName);
		}
		return Names;
	}

	/** Closes any open sequence on exit so one test's selection state never leaks into the next. */
	struct FCloseSequenceOnExit
	{
		~FCloseSequenceOnExit()
		{
			ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSelectionNoSequencerTest,
	"Sequencer.LevelSequenceEditor.Selection.NoSequencer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSelectionNoSequencerTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();

	const FString NoSequencer(TEXT("No level sequence is open in Sequencer"));
	TestTrue(TEXT("SelectTracks raises"), CallLibraryFunction<TArray<UMovieSceneTrack*>>(TEXT("SelectTracks"), TEXT("Tracks"), {}).Contains(NoSequencer));
	TestTrue(TEXT("SelectSections raises"), CallLibraryFunction<TArray<UMovieSceneSection*>>(TEXT("SelectSections"), TEXT("Sections"), {}).Contains(NoSequencer));
	TestTrue(TEXT("SelectChannels raises"), CallLibraryFunction<TArray<FSequencerChannelProxy>>(TEXT("SelectChannels"), TEXT("Channels"), {}).Contains(NoSequencer));
	TestTrue(TEXT("SelectFolders raises"), CallLibraryFunction<TArray<UMovieSceneFolder*>>(TEXT("SelectFolders"), TEXT("Folders"), {}).Contains(NoSequencer));
	TestTrue(TEXT("SelectBindings raises"), CallLibraryFunction<TArray<FMovieSceneBindingProxy>>(TEXT("SelectBindings"), TEXT("ObjectBindings"), {}).Contains(NoSequencer));

	FSelectionScriptCall SetFilter(ULevelSequenceEditorBlueprintLibrary::StaticClass()->GetDefaultObject(), TEXT("SetTrackFilterActive"));
	SetFilter.Param<FText>(TEXT("TrackFilterName")) = FText::FromString(TEXT("Any Filter"));
	SetFilter.Param<bool>(TEXT("bActive")) = true;
	TestTrue(TEXT("SetTrackFilterActive raises"), SetFilter.CallAndCaptureErrors().Contains(NoSequencer));

	FSelectionScriptCall GetText(ULevelSequenceEditorBlueprintLibrary::StaticClass()->GetDefaultObject(), TEXT("GetTrackFilterText"));
	TestTrue(TEXT("GetTrackFilterText raises"), GetText.CallAndCaptureErrors().Contains(NoSequencer));
	TestTrue(TEXT("SetTrackFilterText raises"), CallLibraryFunction<FString>(TEXT("SetTrackFilterText"), TEXT("FilterText"), FString()).Contains(NoSequencer));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSelectionValidationTest,
	"Sequencer.LevelSequenceEditor.Selection.RejectsInvalidEntries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSelectionValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	FSelectionSequence Fixture(TEXT("Local"));
	FSelectionSequence Foreign(TEXT("Foreign"));
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;

	const FString FocusedError(TEXT("must belong to the focused level sequence"));

	ULevelSequenceEditorBlueprintLibrary::EmptySelection();
	ULevelSequenceEditorBlueprintLibrary::SelectTracks({ Fixture.TransformTrack });
	{
		const FString Error = CallLibraryFunction<TArray<UMovieSceneTrack*>>(TEXT("SelectTracks"), TEXT("Tracks"), { Fixture.FloatTrack, Foreign.FloatTrack });
		TestTrue(TEXT("Foreign track raises"), Error.Contains(FocusedError));
		const FString NullError = CallLibraryFunction<TArray<UMovieSceneTrack*>>(TEXT("SelectTracks"), TEXT("Tracks"), { Fixture.FloatTrack, nullptr });
		TestTrue(TEXT("Null track raises"), NullError.Contains(FocusedError));
		const TArray<UMovieSceneTrack*> SelectedTracks = ULevelSequenceEditorBlueprintLibrary::GetSelectedTracks();
		TestTrue(TEXT("Rejected track batch leaves the selection unchanged"), SelectedTracks.Num() == 1 && SelectedTracks[0] == Fixture.TransformTrack);

		const FString ValidError = CallLibraryFunction<TArray<UMovieSceneTrack*>>(TEXT("SelectTracks"), TEXT("Tracks"), { Fixture.FloatTrack });
		TestTrue(TEXT("A valid track raises no error"), ValidError.IsEmpty());
		const TArray<UMovieSceneTrack*> AfterValid = ULevelSequenceEditorBlueprintLibrary::GetSelectedTracks();
		TestTrue(TEXT("Selecting a valid track adds it to the selection"),
			AfterValid.Num() == 2 && AfterValid.Contains(Fixture.TransformTrack) && AfterValid.Contains(Fixture.FloatTrack));
	}

	ULevelSequenceEditorBlueprintLibrary::EmptySelection();
	ULevelSequenceEditorBlueprintLibrary::SelectSections({ Fixture.FloatSection });
	{
		const FString Error = CallLibraryFunction<TArray<UMovieSceneSection*>>(TEXT("SelectSections"), TEXT("Sections"), { Fixture.TransformSection, Foreign.FloatSection });
		TestTrue(TEXT("Foreign section raises"), Error.Contains(FocusedError));
		const FString NullError = CallLibraryFunction<TArray<UMovieSceneSection*>>(TEXT("SelectSections"), TEXT("Sections"), { Fixture.TransformSection, nullptr });
		TestTrue(TEXT("Null section raises"), NullError.Contains(FocusedError));
		const TArray<UMovieSceneSection*> SelectedSections = ULevelSequenceEditorBlueprintLibrary::GetSelectedSections();
		TestTrue(TEXT("Rejected section batch leaves the selection unchanged"), SelectedSections.Num() == 1 && SelectedSections[0] == Fixture.FloatSection);

		const FString ValidError = CallLibraryFunction<TArray<UMovieSceneSection*>>(TEXT("SelectSections"), TEXT("Sections"), { Fixture.TransformSection });
		TestTrue(TEXT("A valid section raises no error"), ValidError.IsEmpty());
		const TArray<UMovieSceneSection*> AfterValid = ULevelSequenceEditorBlueprintLibrary::GetSelectedSections();
		TestTrue(TEXT("Selecting a valid section adds it to the selection"),
			AfterValid.Num() == 2 && AfterValid.Contains(Fixture.TransformSection) && AfterValid.Contains(Fixture.FloatSection));
	}

	ULevelSequenceEditorBlueprintLibrary::EmptySelection();
	{
		const FString Error = CallLibraryFunction<TArray<UMovieSceneFolder*>>(TEXT("SelectFolders"), TEXT("Folders"), { Fixture.Folder, Foreign.Folder });
		TestTrue(TEXT("Foreign folder raises"), Error.Contains(FocusedError));
		const FString NullError = CallLibraryFunction<TArray<UMovieSceneFolder*>>(TEXT("SelectFolders"), TEXT("Folders"), { Fixture.Folder, nullptr });
		TestTrue(TEXT("Null folder raises"), NullError.Contains(FocusedError));
		TestEqual(TEXT("Rejected folder batch selects nothing"), ULevelSequenceEditorBlueprintLibrary::GetSelectedFolders().Num(), 0);

		const FString ValidError = CallLibraryFunction<TArray<UMovieSceneFolder*>>(TEXT("SelectFolders"), TEXT("Folders"), { Fixture.Folder });
		TestTrue(TEXT("A valid folder raises no error"), ValidError.IsEmpty());
		const TArray<UMovieSceneFolder*> AfterValid = ULevelSequenceEditorBlueprintLibrary::GetSelectedFolders();
		TestTrue(TEXT("Selecting a valid folder selects exactly that folder"), AfterValid.Num() == 1 && AfterValid[0] == Fixture.Folder);
	}

	ULevelSequenceEditorBlueprintLibrary::EmptySelection();
	{
		const FMovieSceneBindingProxy InvalidBinding(FGuid(), Fixture.Sequence.Get());
		const FString ForeignError = CallLibraryFunction<TArray<FMovieSceneBindingProxy>>(TEXT("SelectBindings"), TEXT("ObjectBindings"), { Fixture.GetBindingProxy(), Foreign.GetBindingProxy() });
		TestTrue(TEXT("Foreign binding raises"), ForeignError.Contains(FocusedError));
		const FString InvalidError = CallLibraryFunction<TArray<FMovieSceneBindingProxy>>(TEXT("SelectBindings"), TEXT("ObjectBindings"), { Fixture.GetBindingProxy(), InvalidBinding });
		TestTrue(TEXT("Invalid binding raises"), InvalidError.Contains(FocusedError));
		TestEqual(TEXT("Rejected binding batch selects nothing"), ULevelSequenceEditorBlueprintLibrary::GetSelectedBindings().Num(), 0);

		const FString ValidError = CallLibraryFunction<TArray<FMovieSceneBindingProxy>>(TEXT("SelectBindings"), TEXT("ObjectBindings"), { Fixture.GetBindingProxy() });
		TestTrue(TEXT("A valid binding raises no error"), ValidError.IsEmpty());
		const TArray<FMovieSceneBindingProxy> AfterValid = ULevelSequenceEditorBlueprintLibrary::GetSelectedBindings();
		TestTrue(TEXT("Selecting a valid binding selects exactly that binding"),
			AfterValid.Num() == 1 && AfterValid[0].BindingID == Fixture.BindingID && AfterValid[0].Sequence.Get() == Fixture.Sequence.Get());
	}

	ULevelSequenceEditorBlueprintLibrary::EmptySelection();
	{
		const FSequencerChannelProxy ValidChannel(TEXT("Location.X"), Fixture.TransformSection);
		const FSequencerChannelProxy ForeignChannel(TEXT("Float"), Foreign.FloatSection);
		const FString ForeignError = CallLibraryFunction<TArray<FSequencerChannelProxy>>(TEXT("SelectChannels"), TEXT("Channels"), { ValidChannel, ForeignChannel });
		TestTrue(TEXT("Foreign channel raises"), ForeignError.Contains(FocusedError));
		const FString NullError = CallLibraryFunction<TArray<FSequencerChannelProxy>>(TEXT("SelectChannels"), TEXT("Channels"), { ValidChannel, FSequencerChannelProxy(TEXT("Location.X"), nullptr) });
		TestTrue(TEXT("Channel without a section raises"), NullError.Contains(FocusedError));
		TestEqual(TEXT("Rejected channel batch selects nothing"), ULevelSequenceEditorBlueprintLibrary::GetSelectedChannels().Num(), 0);
		TestTrue(TEXT("A valid channel batch still selects"),
			CallLibraryFunction<TArray<FSequencerChannelProxy>>(TEXT("SelectChannels"), TEXT("Channels"), { ValidChannel }).IsEmpty()
			&& GetChannelNames(ULevelSequenceEditorBlueprintLibrary::GetSelectedChannels()).Contains(TEXT("Location.X")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSelectionChannelNameTest,
	"Sequencer.LevelSequenceEditor.Selection.Channels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSelectionChannelNameTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	FSelectionSequence Fixture(TEXT("Channels"));
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;

	// A channel's own name selects just that channel.
	ULevelSequenceEditorBlueprintLibrary::EmptySelection();
	{
		const FString Error = CallLibraryFunction<TArray<FSequencerChannelProxy>>(TEXT("SelectChannels"), TEXT("Channels"),
			{ FSequencerChannelProxy(TEXT("Location.X"), Fixture.TransformSection) });
		TestTrue(TEXT("A channel name raises no error"), Error.IsEmpty());
		const TSet<FName> Selected = GetChannelNames(ULevelSequenceEditorBlueprintLibrary::GetSelectedChannels());
		TestTrue(TEXT("Location.X is selected"), Selected.Contains(TEXT("Location.X")));
		TestFalse(TEXT("Location.Y is not selected"), Selected.Contains(TEXT("Location.Y")));
	}

	// The label of the containing outliner group selects the group's channels, as Control Rig controls are selected by control name.
	ULevelSequenceEditorBlueprintLibrary::EmptySelection();
	{
		const FString Error = CallLibraryFunction<TArray<FSequencerChannelProxy>>(TEXT("SelectChannels"), TEXT("Channels"),
			{ FSequencerChannelProxy(TEXT("Location"), Fixture.TransformSection) });
		TestTrue(TEXT("A group label raises no error"), Error.IsEmpty());
		const TSet<FName> Selected = GetChannelNames(ULevelSequenceEditorBlueprintLibrary::GetSelectedChannels());
		TestTrue(TEXT("Location.X is selected through its group"), Selected.Contains(TEXT("Location.X")));
		TestTrue(TEXT("Location.Y is selected through its group"), Selected.Contains(TEXT("Location.Y")));
		TestTrue(TEXT("Location.Z is selected through its group"), Selected.Contains(TEXT("Location.Z")));
		TestFalse(TEXT("Rotation.X is not selected"), Selected.Contains(TEXT("Rotation.X")));
	}

	// A name matching neither raises, and a valid entry in the same call is not selected either.
	ULevelSequenceEditorBlueprintLibrary::EmptySelection();
	{
		const FString Error = CallLibraryFunction<TArray<FSequencerChannelProxy>>(TEXT("SelectChannels"), TEXT("Channels"),
			{ FSequencerChannelProxy(TEXT("Location.X"), Fixture.TransformSection), FSequencerChannelProxy(TEXT("MissingChannel"), Fixture.TransformSection) });
		TestTrue(TEXT("An unknown channel name raises"), Error.Contains(TEXT("Channel 'MissingChannel' does not exist on its section")));
		TestEqual(TEXT("Rejected call leaves the selection unchanged"), ULevelSequenceEditorBlueprintLibrary::GetSelectedChannels().Num(), 0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSelectionTrackFilterTest,
	"Sequencer.LevelSequenceEditor.Selection.TrackFilters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSelectionTrackFilterTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	FSelectionSequence Fixture(TEXT("Filters"));
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;

	const TArray<FText> FilterNames = ULevelSequenceEditorBlueprintLibrary::GetTrackFilterNames();
	if (!TestFalse(TEXT("Sequencer has track filters"), FilterNames.IsEmpty()))
	{
		return false;
	}

	const FText KnownFilter = FilterNames[0];
	const bool bWasActive = ULevelSequenceEditorBlueprintLibrary::IsTrackFilterActive(KnownFilter);

	auto SetFilter = [](const FText& Name, bool bActive)
	{
		FSelectionScriptCall Call(ULevelSequenceEditorBlueprintLibrary::StaticClass()->GetDefaultObject(), TEXT("SetTrackFilterActive"));
		Call.Param<FText>(TEXT("TrackFilterName")) = Name;
		Call.Param<bool>(TEXT("bActive")) = bActive;
		return Call.CallAndCaptureErrors();
	};

	TestTrue(TEXT("A known filter name raises no error"), SetFilter(KnownFilter, !bWasActive).IsEmpty());
	TestEqual(TEXT("A known filter name changes the filter"), ULevelSequenceEditorBlueprintLibrary::IsTrackFilterActive(KnownFilter), !bWasActive);

	const FText UpperCaseFilter = FText::FromString(KnownFilter.ToString().ToUpper());
	TestTrue(TEXT("Filter names match without regard to case"), SetFilter(UpperCaseFilter, bWasActive).IsEmpty());
	TestEqual(TEXT("A differently cased name changes the filter"), ULevelSequenceEditorBlueprintLibrary::IsTrackFilterActive(KnownFilter), bWasActive);

	const FString UnknownError = SetFilter(FText::FromString(TEXT("Unknown Track Filter For Automation")), true);
	TestTrue(TEXT("An unknown filter name raises"), UnknownError.Contains(TEXT("No track filter is named 'Unknown Track Filter For Automation'")));
	TestFalse(TEXT("The unknown filter is not active"), ULevelSequenceEditorBlueprintLibrary::IsTrackFilterActive(FText::FromString(TEXT("Unknown Track Filter For Automation"))));
	TestEqual(TEXT("The rejected call leaves the known filter unchanged"), ULevelSequenceEditorBlueprintLibrary::IsTrackFilterActive(KnownFilter), bWasActive);
	TestEqual(TEXT("The rejected call leaves the filter list unchanged"), ULevelSequenceEditorBlueprintLibrary::GetTrackFilterNames().Num(), FilterNames.Num());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSelectionTrackFilterTextTest,
	"Sequencer.LevelSequenceEditor.Selection.TrackFilterText",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSelectionTrackFilterTextTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	FSelectionSequence Fixture(TEXT("FilterText"));
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;

	TestTrue(TEXT("Setting the filter text raises no error"), CallLibraryFunction<FString>(TEXT("SetTrackFilterText"), TEXT("FilterText"), TEXT("Binding")).IsEmpty());
	TestEqual(TEXT("The filter text is read back"), ULevelSequenceEditorBlueprintLibrary::GetTrackFilterText(), FString(TEXT("Binding")));
	TestTrue(TEXT("An empty string raises no error"), CallLibraryFunction<FString>(TEXT("SetTrackFilterText"), TEXT("FilterText"), FString()).IsEmpty());
	TestTrue(TEXT("An empty string clears the filter text"), ULevelSequenceEditorBlueprintLibrary::GetTrackFilterText().IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSelectionRangeClearTest,
	"Sequencer.LevelSequenceEditor.Selection.ClearSelectionRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorSelectionRangeClearTest::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
	const FString NoSequencer(TEXT("No level sequence is open in Sequencer"));
	{
		FSelectionScriptCall Clear(ULevelSequenceEditorBlueprintLibrary::StaticClass()->GetDefaultObject(), TEXT("ClearSelectionRange"));
		TestTrue(TEXT("ClearSelectionRange raises without Sequencer"), Clear.CallAndCaptureErrors().Contains(NoSequencer));
		FSelectionScriptCall Has(ULevelSequenceEditorBlueprintLibrary::StaticClass()->GetDefaultObject(), TEXT("HasSelectionRange"));
		TestTrue(TEXT("HasSelectionRange raises without Sequencer"), Has.CallAndCaptureErrors().Contains(NoSequencer));
	}

	FSelectionSequence Fixture(TEXT("ClearSelectionRange"));
	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	FCloseSequenceOnExit CloseOnExit;

	TestFalse(TEXT("No selection range initially"), ULevelSequenceEditorBlueprintLibrary::HasSelectionRange());
	ULevelSequenceEditorBlueprintLibrary::SetSelectionRangeStart(10);
	ULevelSequenceEditorBlueprintLibrary::SetSelectionRangeEnd(20);
	TestTrue(TEXT("Selection range set"), ULevelSequenceEditorBlueprintLibrary::HasSelectionRange());

	ULevelSequenceEditorBlueprintLibrary::ClearSelectionRange();
	TestFalse(TEXT("Selection range cleared"), ULevelSequenceEditorBlueprintLibrary::HasSelectionRange());
	TestTrue(TEXT("Movie scene range is empty"), Fixture.Sequence->GetMovieScene()->GetSelectionRange().IsEmpty());
	TestEqual(TEXT("Cleared start"), ULevelSequenceEditorBlueprintLibrary::GetSelectionRangeStart(), 0);
	TestEqual(TEXT("Cleared end"), ULevelSequenceEditorBlueprintLibrary::GetSelectionRangeEnd(), 0);

	TestTrue(TEXT("Clearing is its own undo step"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo restores the selection range"), ULevelSequenceEditorBlueprintLibrary::HasSelectionRange());
	TestEqual(TEXT("Restored start"), ULevelSequenceEditorBlueprintLibrary::GetSelectionRangeStart(), 10);
	TestEqual(TEXT("Restored end"), ULevelSequenceEditorBlueprintLibrary::GetSelectionRangeEnd(), 20);

	{
		const FName Owner(*FGuid::NewGuid().ToString());
		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Owner, FPackageName::GetLongPackagePath(Fixture.Package->GetName()));
		ON_SCOPE_EXIT
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
		};
		const FString NotVisible(TEXT("The owning asset is not visible in this editor"));
		FSelectionScriptCall Clear(ULevelSequenceEditorBlueprintLibrary::StaticClass()->GetDefaultObject(), TEXT("ClearSelectionRange"));
		TestTrue(TEXT("ClearSelectionRange raises on a hidden sequence"), Clear.CallAndCaptureErrors().Contains(NotVisible));
		FSelectionScriptCall Has(ULevelSequenceEditorBlueprintLibrary::StaticClass()->GetDefaultObject(), TEXT("HasSelectionRange"));
		TestTrue(TEXT("HasSelectionRange raises on a hidden sequence"), Has.CallAndCaptureErrors().Contains(NotVisible));
		TestFalse(TEXT("A hidden sequence keeps its selection range"), Fixture.Sequence->GetMovieScene()->GetSelectionRange().IsEmpty());
	}

	{
		// Sequencer lets users clear the selection range of a read-only sequence, so scripts can too.
		Fixture.Sequence->GetMovieScene()->SetReadOnly(true);
		ON_SCOPE_EXIT
		{
			Fixture.Sequence->GetMovieScene()->SetReadOnly(false);
		};
		FSelectionScriptCall Clear(ULevelSequenceEditorBlueprintLibrary::StaticClass()->GetDefaultObject(), TEXT("ClearSelectionRange"));
		TestTrue(TEXT("ClearSelectionRange raises nothing on a read-only sequence"), Clear.CallAndCaptureErrors().IsEmpty());
		TestTrue(TEXT("A read-only sequence's selection range is cleared"), Fixture.Sequence->GetMovieScene()->GetSelectionRange().IsEmpty());
	}

	ULevelSequenceEditorBlueprintLibrary::ClearSelectionRange();
	TestFalse(TEXT("Clearing an empty range is a no-op"), ULevelSequenceEditorBlueprintLibrary::HasSelectionRange());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
