// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneBindingExtensions.h"
#include "SequencerScriptingAccess.h"
#include "ExtensionLibraries/MovieSceneBindingTagExtensions.h"
#include "ExtensionLibraries/MovieSceneSequenceExtensions.h"
#include "ExtensionLibraries/MovieSceneTrackExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "Delegates/IDelegateInstance.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "IAssetTools.h"
#include "Internationalization/Text.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Math/Color.h"
#include "Math/Range.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneFolder.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSection.h"
#include "MovieSceneTrack.h"
#include "ScopedTransaction.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "Tracks/MovieSceneSubTrack.h"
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
	struct FSequenceStructureAssetFixture
	{
		FSequenceStructureAssetFixture()
			: Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/SequenceStructurePermissions/%s"), *Owner.ToString()))
		{
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), "Sequence", RF_Public | RF_Standalone));
			Sequence->Initialize();
			UMovieScene* Scene = Sequence->GetMovieScene();
			BindingName = TEXT("InternalBinding");
			Scene->AddPossessable(BindingName, AStaticMeshActor::StaticClass());
			Track = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
			Folder = UMovieSceneSequenceExtensions::AddRootFolderToSequence(Sequence.Get(), TEXT("Original"));
			MarkerIndex = UMovieSceneSequenceExtensions::AddMarkedFrameRangeToSequence(Sequence.Get(),
				FFrameNumber(50), FFrameNumber(50), EMovieSceneTimeUnit::TickResolution, TEXT("OriginalMarker"));
			Package->SetDirtyFlag(false);
		}

		~FSequenceStructureAssetFixture()
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		FName Owner;
		FString FolderPath;
		FString BindingName;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		UMovieSceneTrack* Track = nullptr;
		UMovieSceneFolder* Folder = nullptr;
		int32 MarkerIndex = INDEX_NONE;
	};
}

// The listed section groups expanded to their members, for comparison with expected groups
static TArray<TArray<UMovieSceneSection*>> ListSectionGroups(UMovieSceneSequence* const InSequence)
{
	TArray<TArray<UMovieSceneSection*>> Groups;
	for (UMovieSceneSection* const Section : UMovieSceneSequenceExtensions::GetSectionGroups(InSequence))
	{
		Groups.Add(UMovieSceneSequenceExtensions::GetSectionGroup(InSequence, Section));
	}

	return Groups;
}

// Adds a section with a start and an end frame, since a bool section is infinite by default and cannot be grouped
static UMovieSceneSection* AddFiniteSection(UMovieSceneTrack* const InTrack)
{
	UMovieSceneSection* const Section = UMovieSceneTrackExtensions::AddSection(InTrack);
	if (Section)
	{
		Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(100)));
	}

	return Section;
}

BEGIN_DEFINE_SPEC(FMovieSceneSequenceStructureExtensionsSpec, "AI.Sequencer.MovieSceneSequenceStructureExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<ULevelSequence> OtherSequence;
	UMovieScene::FIsTrackClassAllowedEvent PreviousClassFilter;
END_DEFINE_SPEC(FMovieSceneSequenceStructureExtensionsSpec)

void FMovieSceneSequenceStructureExtensionsSpec::Define()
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
	});

	AfterEach([this]()
	{
		Sequence.Reset();
		OtherSequence.Reset();
		UMovieScene::IsTrackClassAllowedEvent = PreviousClassFilter;
	});

	It("exposes reviewed static tools with reviewed Blueprint and Python binding flags", [this]()
	{
		UClass* LibraryClass = UMovieSceneSequenceExtensions::StaticClass();
		TestTrue(TEXT("Provider interface"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));
		const TSet<FName> ReadNames = { "GetBindingID", "GetPortableBindingID", "GetTracks", "GetBindings", "FindBindingByName", "GetRootFoldersInSequence",
			"GetSectionGroup", "GetSectionGroups", "GetMarkedFramesFromSequence", "FindMarkedFrameByLabel", "AreMarkedFramesShownGlobally", "IsPlaybackRangeLocked",
			"FindBindingByTag", "FindBindingsByTag", "GetViewRangeStart", "GetViewRangeEnd",
			"GetWorkRangeStart", "GetWorkRangeEnd",
			"GetDisplayRate", "GetTickResolution", "GetPlaybackStart", "GetPlaybackEnd", "GetEvaluationType", "GetClockSource", "GetCustomClockSource", "GetSequenceFlags" };
		const TSet<FName> WriteNames = { "AddTrack", "RemoveTrack", "AddEmptyBinding", "AddRootFolderToSequence", "RemoveRootFolderFromSequence",
			"GroupSections", "UngroupSection", "AddMarkedFrameRangeToSequence", "DeleteMarkedFrame", "DeleteMarkedFrames", "SetMarkedFramesShownGlobally", "ClearMarkedFramesShownGlobally", "SetPlaybackRangeLocked",
			"SetViewRange", "SetWorkRange",
			"SetDisplayRate", "SetTickResolution", "SetPlaybackStart", "SetPlaybackEnd", "SetPlaybackRange", "SetEvaluationType", "SetClockSource", "SetCustomClockSource", "SetSequenceFlag" };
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
			const bool bPythonOnly = Name == "FindBindingByTag" || Name == "FindBindingsByTag" || Name == "AddEmptyBinding"
				|| Name == "SetViewRange" || Name == "SetWorkRange" || Name == "SetPlaybackRange"
				|| Name == "SetCustomClockSource" || Name == "GetCustomClockSource"
				|| Name == "GetSequenceFlags" || Name == "SetSequenceFlag"
				|| Name == "AreMarkedFramesShownGlobally" || Name == "SetMarkedFramesShownGlobally" || Name == "ClearMarkedFramesShownGlobally"
				|| Name == "GroupSections" || Name == "UngroupSection" || Name == "GetSectionGroup" || Name == "GetSectionGroups";
			TestEqual(TEXT("Blueprint callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable), !bPythonOnly);
			TestTrue(TEXT("Python exposure"), Function->HasMetaData(bPythonOnly ? "PythonCallable" : "ScriptMethod"));
			if (Name == "SetViewRange" || Name == "SetWorkRange" || Name == "SetPlaybackRange"
				|| Name == "GroupSections" || Name == "UngroupSection" || Name == "GetSectionGroup" || Name == "GetSectionGroups")
			{
				TestTrue(TEXT("Sequence script method"), Function->HasMetaData("ScriptMethod"));
			}
			TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"),
				ReadNames.Contains(Name) ? FString(TEXT("Read")) : FString(TEXT("Write")));
		}
		TestEqual(TEXT("Every reviewed tool is exposed"), ToolCount, ReadNames.Num() + WriteNames.Num());
		TestTrue(TEXT("Root folder getter remains pure"), LibraryClass->FindFunctionByName("GetRootFoldersInSequence")->HasAnyFunctionFlags(FUNC_BlueprintPure));
	});

	It("returns only root tracks and one camera cut while removing owned root and binding tracks", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FGuid BindingID = Scene->AddPossessable(TEXT("Bound"), AStaticMeshActor::StaticClass());
		UMovieSceneTrack* Root = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		UMovieSceneTrack* Bound = Scene->AddTrack(UMovieSceneBoolTrack::StaticClass(), BindingID);
		UMovieSceneTrack* Cut = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneCameraCutTrack::StaticClass());
		TestNotNull(TEXT("Root track"), Root);
		TestNotNull(TEXT("Binding track"), Bound);
		TestNotNull(TEXT("Camera cut"), Cut);
		TestEqual(TEXT("Repeated camera-cut add keeps dedicated slot"),
			UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneCameraCutTrack::StaticClass()), Cut);
		const TArray<UMovieSceneTrack*> Tracks = UMovieSceneSequenceExtensions::GetTracks(Sequence.Get());
		TestEqual(TEXT("Root and camera cut only"), Tracks.Num(), 2);
		TestTrue(TEXT("Root included"), Tracks.Contains(Root));
		TestTrue(TEXT("Cut included"), Tracks.Contains(Cut));
		TestFalse(TEXT("Binding track excluded"), Tracks.Contains(Bound));
		TestTrue(TEXT("Owned binding track removed"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), Bound));
		TestFalse(TEXT("Repeated binding-track removal is a no-op"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), Bound));
		TestTrue(TEXT("Root removed"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), Root));
		TestTrue(TEXT("Cut removed"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), Cut));
		TestTrue(TEXT("Root tracks empty"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).IsEmpty());
	});

	It("preserves binding GUIDs and finds internal names rather than display labels", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FGuid First = Scene->AddPossessable(TEXT("InternalOne"), AStaticMeshActor::StaticClass());
		const FGuid Second = Scene->AddPossessable(TEXT("InternalTwo"), AStaticMeshActor::StaticClass());
		Scene->SetObjectDisplayName(First, FText::FromString(TEXT("Visible Label")));
		const TArray<FMovieSceneBindingProxy> Bindings = UMovieSceneSequenceExtensions::GetBindings(Sequence.Get());
		TestEqual(TEXT("Two bindings"), Bindings.Num(), 2);
		TestTrue(TEXT("First exact proxy"), Bindings.Contains(FMovieSceneBindingProxy(First, Sequence.Get())));
		TestTrue(TEXT("Second exact proxy"), Bindings.Contains(FMovieSceneBindingProxy(Second, Sequence.Get())));
		const FMovieSceneBindingProxy Found = UMovieSceneSequenceExtensions::FindBindingByName(Sequence.Get(), TEXT("InternalOne"));
		TestEqual(TEXT("Internal-name GUID"), Found.BindingID, First);
		TestEqual(TEXT("Owning sequence"), Found.Sequence.Get(), static_cast<UMovieSceneSequence*>(Sequence.Get()));
		TestFalse(TEXT("Display label does not match"), UMovieSceneSequenceExtensions::FindBindingByName(Sequence.Get(), TEXT("Visible Label")).BindingID.IsValid());
		TestFalse(TEXT("Unknown name returns invalid proxy"), UMovieSceneSequenceExtensions::FindBindingByName(Sequence.Get(), TEXT("Missing")).BindingID.IsValid());
	});

	It("adds an empty binding as Sequencer's New Empty Binding does: no class and one empty locator", [this]()
	{
		const FMovieSceneBindingProxy Binding = UMovieSceneSequenceExtensions::AddEmptyBinding(Sequence.Get());
		if (!TestTrue(TEXT("AddEmptyBinding returns a binding"), Binding.BindingID.IsValid() && Binding.Sequence == Sequence.Get()))
		{
			return;
		}
		const FMovieScenePossessable* Possessable = Sequence->GetMovieScene()->FindPossessable(Binding.BindingID);
		if (!TestNotNull(TEXT("The binding is a possessable"), Possessable))
		{
			return;
		}
		TestEqual(TEXT("The default name matches Sequencer's"), Possessable->GetName(), FString(TEXT("EmptyBinding")));
		TestNull(TEXT("The binding has no object class"), Possessable->GetPossessedObjectClass());
		TestFalse(TEXT("The binding has no parent"), Possessable->GetParent().IsValid());
		const TArrayView<const FMovieSceneBindingReference> References = Sequence->GetBindingReferences()->GetReferences(Binding.BindingID);
		TestEqual(TEXT("The binding holds one reference"), References.Num(), 1);
		TestTrue(TEXT("The reference locates nothing"), References.Num() == 1 && References[0].Locator.IsEmpty() && References[0].CustomBinding == nullptr);
	});

	It("appends a number to default and requested empty binding names that are taken", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		auto AddAndGetName = [this, Scene](const FString& Name)
		{
			const FMovieScenePossessable* Possessable = Scene->FindPossessable(UMovieSceneSequenceExtensions::AddEmptyBinding(Sequence.Get(), Name).BindingID);
			return Possessable ? Possessable->GetName() : FString();
		};
		TestEqual(TEXT("First default name"), AddAndGetName(FString()), FString(TEXT("EmptyBinding")));
		TestEqual(TEXT("Taken default name"), AddAndGetName(FString()), FString(TEXT("EmptyBinding2")));
		TestEqual(TEXT("Requested name"), AddAndGetName(TEXT("Hero")), FString(TEXT("Hero")));
		TestEqual(TEXT("Taken requested name"), AddAndGetName(TEXT("Hero")), FString(TEXT("Hero2")));
		TestEqual(TEXT("Four bindings"), Scene->GetPossessableCount(), 4);
	});

	It("rejects a null or read-only sequence without adding an empty binding", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieScene* Scene = Sequence->GetMovieScene();
		TestTrue(TEXT("Null sequence"), IsSingleError(CaptureScriptErrors([this]()
		{
			TestFalse(TEXT("Null sequence result"), UMovieSceneSequenceExtensions::AddEmptyBinding(nullptr).BindingID.IsValid());
		}), TEXT("on a null sequence")));
		Scene->SetReadOnly(true);
		TestTrue(TEXT("Read-only scene"), IsSingleError(CaptureScriptErrors([this]()
		{
			TestFalse(TEXT("Read-only scene result"), UMovieSceneSequenceExtensions::AddEmptyBinding(Sequence.Get()).BindingID.IsValid());
		}), TEXT("The owning movie scene is read-only")));
		Scene->SetReadOnly(false);
		TestEqual(TEXT("No binding added"), Scene->GetPossessableCount(), 0);
		TestEqual(TEXT("No binding reference added"), Sequence->GetBindingReferences()->GetAllReferences().Num(), 0);
	});

	It("returns an invalid binding ID without an error when no binding carries the tag", [this]()
	{
		FMovieSceneObjectBindingID Found;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &Found]()
		{
			Found = UMovieSceneSequenceExtensions::FindBindingByTag(Sequence.Get(), TEXT("MissingTag"));
		});
		TestEqual(TEXT("Missing tag raises nothing"), Errors.Num(), 0);
		TestFalse(TEXT("Missing tag returns an invalid ID"), Found.IsValid());
	});

	It("keeps root folders distinct from descendants and rejects foreign or child removal", [this]()
	{
		UMovieSceneFolder* Root = UMovieSceneSequenceExtensions::AddRootFolderToSequence(Sequence.Get(), TEXT("Root"));
		UMovieSceneFolder* Child = NewObject<UMovieSceneFolder>(Sequence->GetMovieScene(), NAME_None, RF_Transactional);
		Root->AddChildFolder(Child);
		UMovieSceneFolder* Foreign = UMovieSceneSequenceExtensions::AddRootFolderToSequence(OtherSequence.Get(), TEXT("Foreign"));
		const TArray<UMovieSceneFolder*> Roots = UMovieSceneSequenceExtensions::GetRootFoldersInSequence(Sequence.Get());
		TestEqual(TEXT("One root"), Roots.Num(), 1);
		TestTrue(TEXT("Root present"), Roots.Contains(Root));
		TestFalse(TEXT("Child excluded"), Roots.Contains(Child));
		using namespace UE::SequencerScripting::Tests;
		TestTrue(TEXT("Child refusal"), IsSingleError(CaptureScriptErrors([this, Child]()
		{
			UMovieSceneSequenceExtensions::RemoveRootFolderFromSequence(Sequence.Get(), Child);
		}), TEXT("The specified folder is not a root folder")));
		TestTrue(TEXT("Foreign refusal"), IsSingleError(CaptureScriptErrors([this, Foreign]()
		{
			UMovieSceneSequenceExtensions::RemoveRootFolderFromSequence(Sequence.Get(), Foreign);
		}), TEXT("Folder does not belong to the given sequence")));
		TestTrue(TEXT("Root retained"), UMovieSceneSequenceExtensions::GetRootFoldersInSequence(Sequence.Get()).Contains(Root));
		TestTrue(TEXT("Child retained"), Root->GetChildFolders().Contains(Child));
		TestTrue(TEXT("Foreign root retained"), UMovieSceneSequenceExtensions::GetRootFoldersInSequence(OtherSequence.Get()).Contains(Foreign));
		UMovieSceneSequenceExtensions::RemoveRootFolderFromSequence(Sequence.Get(), Root);
		TestTrue(TEXT("Root removed"), UMovieSceneSequenceExtensions::GetRootFoldersInSequence(Sequence.Get()).IsEmpty());
		TestTrue(TEXT("Removed folder retains children"), Root->GetChildFolders().Contains(Child));
	});

	It("groups sections, merges their groups, reports and lists them in order and ungroups them", [this]()
	{
		UMovieSceneTrack* const Track = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		UMovieSceneSection* const First = AddFiniteSection(Track);
		UMovieSceneSection* const Second = AddFiniteSection(Track);
		UMovieSceneSection* const Third = AddFiniteSection(Track);
		auto GroupOf = [this](UMovieSceneSection* const Section)
		{
			return UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), Section);
		};
		TestTrue(TEXT("Ungrouped by default"), GroupOf(First).IsEmpty());
		TestTrue(TEXT("No groups by default"), ListSectionGroups(Sequence.Get()).IsEmpty());
		UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { First, Second });
		TestTrue(TEXT("Pair from first"), GroupOf(First) == TArray<UMovieSceneSection*>({ First, Second }));
		TestTrue(TEXT("Pair from second"), GroupOf(Second) == TArray<UMovieSceneSection*>({ First, Second }));
		TestTrue(TEXT("Third ungrouped"), GroupOf(Third).IsEmpty());
		TestTrue(TEXT("One group listed"), ListSectionGroups(Sequence.Get()) == TArray<TArray<UMovieSceneSection*>>({ { First, Second } }));
		TestTrue(TEXT("First section represents the group"), UMovieSceneSequenceExtensions::GetSectionGroups(Sequence.Get()) == TArray<UMovieSceneSection*>({ First }));
		UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { Third, Second });
		TestTrue(TEXT("Merged into the existing group"), GroupOf(Third) == TArray<UMovieSceneSection*>({ First, Second, Third }));
		TestTrue(TEXT("Merged group listed once"), ListSectionGroups(Sequence.Get()) == TArray<TArray<UMovieSceneSection*>>({ { First, Second, Third } }));
		UMovieSceneSequenceExtensions::UngroupSection(Sequence.Get(), Second);
		TestTrue(TEXT("Second ungrouped"), GroupOf(Second).IsEmpty());
		TestTrue(TEXT("Pair remains"), GroupOf(First) == TArray<UMovieSceneSection*>({ First, Third }));
		UMovieSceneSequenceExtensions::UngroupSection(Sequence.Get(), First);
		TestTrue(TEXT("Lone section dissolves the group"), GroupOf(Third).IsEmpty());
		TestTrue(TEXT("No groups listed"), ListSectionGroups(Sequence.Get()).IsEmpty());
		TestFalse(TEXT("No scene group remains"), Sequence->GetMovieScene()->IsSectionInGroup(*Third));
	});

	It("merges two existing groups and a loose section into one group", [this]()
	{
		UMovieSceneTrack* const Track = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		UMovieSceneSection* const A = AddFiniteSection(Track);
		UMovieSceneSection* const B = AddFiniteSection(Track);
		UMovieSceneSection* const C = AddFiniteSection(Track);
		UMovieSceneSection* const D = AddFiniteSection(Track);
		UMovieSceneSection* const E = AddFiniteSection(Track);
		UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { A, B });
		UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { C, D });
		TestTrue(TEXT("Two groups listed"), ListSectionGroups(Sequence.Get()) == TArray<TArray<UMovieSceneSection*>>({ { A, B }, { C, D } }));
		TestTrue(TEXT("Each group represented once"), UMovieSceneSequenceExtensions::GetSectionGroups(Sequence.Get()) == TArray<UMovieSceneSection*>({ A, C }));
		UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { A, C, E });
		// The engine appends the first section's group to the second section's group, then the loose section
		const TArray<UMovieSceneSection*> Merged = { C, D, A, B, E };
		for (UMovieSceneSection* const Member : Merged)
		{
			TestTrue(TEXT("Merged group from each member"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), Member) == Merged);
		}

		TestTrue(TEXT("Merged group listed once"), ListSectionGroups(Sequence.Get()) == TArray<TArray<UMovieSceneSection*>>({ Merged }));
		TestTrue(TEXT("Merged group represented once"), UMovieSceneSequenceExtensions::GetSectionGroups(Sequence.Get()) == TArray<UMovieSceneSection*>({ A }));
	});

	It("keeps a group whose member left its track, hides that member and lets the held member dissolve it", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieSceneTrack* const Track = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		UMovieSceneSection* const Kept = AddFiniteSection(Track);
		UMovieSceneSection* const Removed = AddFiniteSection(Track);
		UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { Kept, Removed });
		UMovieSceneTrackExtensions::RemoveSection(Track, Removed);
		const UMovieScene* const Scene = Sequence->GetMovieScene();
		TestTrue(TEXT("Scene still groups the removed member"), Scene->IsSectionInGroup(*Removed));
		TestTrue(TEXT("Removed member hidden"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), Kept) == TArray<UMovieSceneSection*>({ Kept }));
		TestTrue(TEXT("Listed without the removed member"), ListSectionGroups(Sequence.Get()) == TArray<TArray<UMovieSceneSection*>>({ { Kept } }));
		TestTrue(TEXT("Removed member group read rejected"), IsSingleError(CaptureScriptErrors([this, Removed]()
		{
			TestTrue(TEXT("Removed member group read result"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), Removed).IsEmpty());
		}), TEXT("is not in a track of the given sequence")));
		TestTrue(TEXT("Removed member ungroup rejected"), IsSingleError(CaptureScriptErrors([this, Removed]()
		{
			UMovieSceneSequenceExtensions::UngroupSection(Sequence.Get(), Removed);
		}), TEXT("is not in a track of the given sequence")));
		TestTrue(TEXT("Held member ungroups"), CaptureScriptErrors([this, Kept]()
		{
			UMovieSceneSequenceExtensions::UngroupSection(Sequence.Get(), Kept);
		}).IsEmpty());
		TestFalse(TEXT("Group dissolved for the held member"), Scene->IsSectionInGroup(*Kept));
		TestFalse(TEXT("Group dissolved for the removed member"), Scene->IsSectionInGroup(*Removed));
	});

	It("hides a member whose track was removed from the sequence and lets the held member dissolve the group", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieSceneTrack* const Track = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		UMovieSceneTrack* const RemovedTrack = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		UMovieSceneSection* const Kept = AddFiniteSection(Track);
		UMovieSceneSection* const Orphan = AddFiniteSection(RemovedTrack);
		UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { Kept, Orphan });
		TestTrue(TEXT("Track removed"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), RemovedTrack));
		const UMovieScene* const Scene = Sequence->GetMovieScene();
		TestTrue(TEXT("Scene still groups the orphan"), Scene->IsSectionInGroup(*Orphan));
		TestTrue(TEXT("Orphan hidden"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), Kept) == TArray<UMovieSceneSection*>({ Kept }));
		TestTrue(TEXT("Orphan rejected"), IsSingleError(CaptureScriptErrors([this, Orphan]()
		{
			TestTrue(TEXT("Orphan group read result"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), Orphan).IsEmpty());
		}), TEXT("is not in a track of the given sequence")));
		TestTrue(TEXT("Held member ungroups"), CaptureScriptErrors([this, Kept]()
		{
			UMovieSceneSequenceExtensions::UngroupSection(Sequence.Get(), Kept);
		}).IsEmpty());
		TestFalse(TEXT("Group dissolved for the held member"), Scene->IsSectionInGroup(*Kept));
		TestFalse(TEXT("Group dissolved for the orphan"), Scene->IsSectionInGroup(*Orphan));
	});

	It("rejects null, foreign, removed, duplicate, infinite and ungrouped sections in group calls without mutation", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieSceneTrack* const Track = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		UMovieSceneSection* const First = AddFiniteSection(Track);
		UMovieSceneSection* const Second = AddFiniteSection(Track);
		UMovieSceneSection* const Infinite = UMovieSceneTrackExtensions::AddSection(Track);
		Infinite->SetRange(TRange<FFrameNumber>::All());
		UMovieSceneSection* const Removed = AddFiniteSection(Track);
		UMovieSceneTrackExtensions::RemoveSection(Track, Removed);
		UMovieSceneSection* const Foreign = AddFiniteSection(
			UMovieSceneSequenceExtensions::AddTrack(OtherSequence.Get(), UMovieSceneBoolTrack::StaticClass()));
		auto ExpectError = [this](const TCHAR* What, const TCHAR* Text, TFunctionRef<void()> Call)
		{
			TestTrue(What, IsSingleError(CaptureScriptErrors(Call), Text));
		};
		ExpectError(TEXT("Null sequence group"), TEXT("on a null sequence"), [First, Second]()
		{
			UMovieSceneSequenceExtensions::GroupSections(nullptr, { First, Second });
		});
		ExpectError(TEXT("Null sequence ungroup"), TEXT("on a null sequence"), [First]()
		{
			UMovieSceneSequenceExtensions::UngroupSection(nullptr, First);
		});
		ExpectError(TEXT("Null sequence group read"), TEXT("on a null sequence"), [this, First]()
		{
			TestTrue(TEXT("Null sequence group read result"), UMovieSceneSequenceExtensions::GetSectionGroup(nullptr, First).IsEmpty());
		});
		ExpectError(TEXT("Null sequence groups read"), TEXT("on a null sequence"), [this]()
		{
			TestTrue(TEXT("Null sequence groups read result"), UMovieSceneSequenceExtensions::GetSectionGroups(nullptr).IsEmpty());
		});
		ExpectError(TEXT("Null section group"), TEXT("Sections[1] is null"), [this, First]()
		{
			UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { First, nullptr });
		});
		ExpectError(TEXT("Null section ungroup"), TEXT("Cannot ungroup a null section"), [this]()
		{
			UMovieSceneSequenceExtensions::UngroupSection(Sequence.Get(), nullptr);
		});
		ExpectError(TEXT("Null section group read"), TEXT("Cannot get the group of a null section"), [this]()
		{
			TestTrue(TEXT("Null section group read result"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), nullptr).IsEmpty());
		});
		ExpectError(TEXT("Foreign section group"), TEXT("is not in a track of the given sequence"), [this, First, Foreign]()
		{
			UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { First, Foreign });
		});
		ExpectError(TEXT("Foreign section ungroup"), TEXT("is not in a track of the given sequence"), [this, Foreign]()
		{
			UMovieSceneSequenceExtensions::UngroupSection(Sequence.Get(), Foreign);
		});
		ExpectError(TEXT("Foreign section group read"), TEXT("is not in a track of the given sequence"), [this, Foreign]()
		{
			TestTrue(TEXT("Foreign section group read result"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), Foreign).IsEmpty());
		});
		ExpectError(TEXT("Removed section group"), TEXT("is not in a track of the given sequence"), [this, First, Removed]()
		{
			UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { First, Removed });
		});
		ExpectError(TEXT("Single section"), TEXT("Grouping requires at least two distinct sections"), [this, First]()
		{
			UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { First });
		});
		ExpectError(TEXT("Duplicate section"), TEXT("Grouping requires at least two distinct sections"), [this, First]()
		{
			UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { First, First });
		});
		ExpectError(TEXT("Infinite section"), TEXT("has neither a start nor an end frame and cannot be grouped"), [this, First, Infinite]()
		{
			UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { First, Infinite });
		});
		ExpectError(TEXT("Ungrouped section"), TEXT("The section is not in a group"), [this, First]()
		{
			UMovieSceneSequenceExtensions::UngroupSection(Sequence.Get(), First);
		});
		const UMovieScene* const Scene = Sequence->GetMovieScene();
		TestFalse(TEXT("First stays ungrouped"), Scene->IsSectionInGroup(*First));
		TestFalse(TEXT("Second stays ungrouped"), Scene->IsSectionInGroup(*Second));
		TestFalse(TEXT("Infinite stays ungrouped"), Scene->IsSectionInGroup(*Infinite));
		TestFalse(TEXT("Removed stays ungrouped"), Scene->IsSectionInGroup(*Removed));
		TestFalse(TEXT("Foreign stays ungrouped"), OtherSequence->GetMovieScene()->IsSectionInGroup(*Foreign));
		TestTrue(TEXT("No groups listed"), ListSectionGroups(Sequence.Get()).IsEmpty());
	});

	It("rejects nulls, empty names, abstract classes, and foreign camera-cut tracks without mutation", [this]()
	{
		UMovieSceneTrack* LocalCut = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneCameraCutTrack::StaticClass());
		UMovieSceneTrack* ForeignCut = UMovieSceneSequenceExtensions::AddTrack(OtherSequence.Get(), UMovieSceneCameraCutTrack::StaticClass());
		using namespace UE::SequencerScripting::Tests;
		auto ExpectError = [this](const TCHAR* What, const TCHAR* Text, TFunctionRef<void()> Call)
		{
			TestTrue(What, IsSingleError(CaptureScriptErrors(Call), Text));
		};
		ExpectError(TEXT("Null sequence read"), TEXT("on a null sequence"), [this]()
		{
			TestTrue(TEXT("Null sequence read result"), UMovieSceneSequenceExtensions::GetTracks(nullptr).IsEmpty());
		});
		ExpectError(TEXT("Null sequence write"), TEXT("on a null sequence"), [this]()
		{
			TestNull(TEXT("Null sequence write result"), UMovieSceneSequenceExtensions::AddTrack(nullptr, UMovieSceneBoolTrack::StaticClass()));
		});
		ExpectError(TEXT("Null class"), TEXT("AddTrack requires a concrete movie scene track class"), [this]()
		{
			TestNull(TEXT("Null class result"), UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), TSubclassOf<UMovieSceneTrack>()));
		});
		ExpectError(TEXT("Abstract class"), TEXT("AddTrack requires a concrete movie scene track class"), [this]()
		{
			TestNull(TEXT("Abstract class result"), UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneTrack::StaticClass()));
		});
		ExpectError(TEXT("Null track"), TEXT("Cannot call RemoveTrack on a null track"), [this]()
		{
			TestFalse(TEXT("Null track result"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), nullptr));
		});
		TestTrue(TEXT("Foreign cut silently refused"), CaptureScriptErrors([this, ForeignCut]()
		{
			TestFalse(TEXT("Foreign cut result"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), ForeignCut));
		}).IsEmpty());
		TestEqual(TEXT("Foreign camera cut retained"), OtherSequence->GetMovieScene()->GetCameraCutTrack(), ForeignCut);
		ExpectError(TEXT("Empty binding name"), TEXT("Cannot find a binding with an empty name"), [this]()
		{
			TestFalse(TEXT("Empty binding name result"), UMovieSceneSequenceExtensions::FindBindingByName(Sequence.Get(), TEXT("")).BindingID.IsValid());
		});
		ExpectError(TEXT("Empty folder name"), TEXT("Cannot add a root folder with an empty name"), [this]()
		{
			TestNull(TEXT("Empty folder name result"), UMovieSceneSequenceExtensions::AddRootFolderToSequence(Sequence.Get(), TEXT("")));
		});
		ExpectError(TEXT("Null root folder"), TEXT("Cannot remove a null root folder"), [this]()
		{
			UMovieSceneSequenceExtensions::RemoveRootFolderFromSequence(Sequence.Get(), nullptr);
		});
		ExpectError(TEXT("Null playback-range lock write"), TEXT("Cannot access playback range lock on a null sequence"), []()
		{
			UMovieSceneSequenceExtensions::SetPlaybackRangeLocked(nullptr, true);
		});
		ExpectError(TEXT("Null playback-range lock read"), TEXT("Cannot access playback range lock on a null sequence"), [this]()
		{
			TestFalse(TEXT("Null playback-range lock reads unlocked"), UMovieSceneSequenceExtensions::IsPlaybackRangeLocked(nullptr));
		});
		ExpectError(TEXT("Null global mark visibility write"), TEXT("Cannot access global mark visibility on a null sequence"), []()
		{
			UMovieSceneSequenceExtensions::SetMarkedFramesShownGlobally(nullptr, true);
		});
		ExpectError(TEXT("Null global mark visibility read"), TEXT("Cannot access global mark visibility on a null sequence"), [this]()
		{
			TestFalse(TEXT("Null global mark visibility reads hidden"), UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(nullptr));
		});
		ExpectError(TEXT("Null global mark visibility clear"), TEXT("Cannot access global mark visibility on a null sequence"), []()
		{
			UMovieSceneSequenceExtensions::ClearMarkedFramesShownGlobally(nullptr);
		});
		TestEqual(TEXT("Target camera cut unaffected"), Sequence->GetMovieScene()->GetCameraCutTrack(), LocalCut);
		TestTrue(TEXT("No extra root tracks"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).Num() == 1);
		TestTrue(TEXT("No root folders"), UMovieSceneSequenceExtensions::GetRootFoldersInSequence(Sequence.Get()).IsEmpty());
	});

	It("respects the editor track class filter and scene read-only state", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		UMovieSceneTrack* Existing = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		UMovieSceneFolder* Folder = UMovieSceneSequenceExtensions::AddRootFolderToSequence(Sequence.Get(), TEXT("Existing"));
		UMovieSceneSection* const First = AddFiniteSection(Existing);
		UMovieSceneSection* const Second = AddFiniteSection(Existing);
		UMovieScene::IsTrackClassAllowedEvent.BindLambda([](UClass*)
		{
			return false;
		});
		using namespace UE::SequencerScripting::Tests;
		const TArray<FString> FilterErrors = CaptureScriptErrors([this]()
		{
			TestNull(TEXT("Class filter blocks track"), UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass()));
		});
		TestTrue(TEXT("Filter error"), IsSingleError(FilterErrors, TEXT("Failed to add a track of this type to the sequence")));
		UMovieScene::IsTrackClassAllowedEvent.BindLambda([](UClass*)
		{
			return true;
		});
		Scene->SetGloballyShowMarkedFrames(true);
		Scene->SetReadOnly(true);
		const TArray<FString> SceneErrors = CaptureScriptErrors([&]()
		{
			TestTrue(TEXT("Read-only scene still readable"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).Contains(Existing));
			TestNull(TEXT("Read-only scene blocks AddTrack"), UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass()));
			TestFalse(TEXT("Read-only scene blocks RemoveTrack"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), Existing));
			TestNull(TEXT("Read-only scene blocks AddRootFolder"), UMovieSceneSequenceExtensions::AddRootFolderToSequence(Sequence.Get(), TEXT("Blocked")));
			UMovieSceneSequenceExtensions::RemoveRootFolderFromSequence(Sequence.Get(), Folder);
			UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { First, Second });
			UMovieSceneSequenceExtensions::UngroupSection(Sequence.Get(), First);
			TestTrue(TEXT("Read-only scene group remains readable"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), First).IsEmpty());
			TestTrue(TEXT("Read-only scene groups remain listable"), UMovieSceneSequenceExtensions::GetSectionGroups(Sequence.Get()).IsEmpty());
			UMovieSceneSequenceExtensions::SetPlaybackRangeLocked(Sequence.Get(), true);
			TestFalse(TEXT("Read-only scene lock remains readable and unchanged"), UMovieSceneSequenceExtensions::IsPlaybackRangeLocked(Sequence.Get()));
			UMovieSceneSequenceExtensions::SetMarkedFramesShownGlobally(Sequence.Get(), false);
			TestTrue(TEXT("Read-only scene global mark visibility remains readable and unchanged"), UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(Sequence.Get()));
			UMovieSceneSequenceExtensions::ClearMarkedFramesShownGlobally(Sequence.Get());
		});
		TestEqual(TEXT("Nine scene errors"), SceneErrors.Num(), 9);
		TestTrue(TEXT("Read-only scene diagnostic"), AllErrorsContain(SceneErrors, TEXT("The owning movie scene is read-only")));
		TestTrue(TEXT("Existing track retained"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).Contains(Existing));
		TestTrue(TEXT("Existing folder retained"), UMovieSceneSequenceExtensions::GetRootFoldersInSequence(Sequence.Get()).Contains(Folder));
		TestFalse(TEXT("Sections stay ungrouped"), Scene->IsSectionInGroup(*First));
		Scene->SetReadOnly(false);
	});

	It("records track and root-folder additions in the caller transaction", [this]()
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
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSequenceStructureExtensionsTests", "AddStructure", "Add sequence structure"));
			UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
			UMovieSceneSequenceExtensions::AddRootFolderToSequence(Sequence.Get(), TEXT("Undoable"));
		}
		TestEqual(TEXT("Track added"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).Num(), 1);
		TestEqual(TEXT("Folder added"), UMovieSceneSequenceExtensions::GetRootFoldersInSequence(Sequence.Get()).Num(), 1);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Track undone"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).IsEmpty());
		TestTrue(TEXT("Folder undone"), UMovieSceneSequenceExtensions::GetRootFoldersInSequence(Sequence.Get()).IsEmpty());
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestEqual(TEXT("Track redone"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).Num(), 1);
		TestEqual(TEXT("Folder redone"), UMovieSceneSequenceExtensions::GetRootFoldersInSequence(Sequence.Get()).Num(), 1);
	});

	It("records section grouping and ungrouping in the caller transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}

		UMovieSceneTrack* const Track = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		UMovieSceneSection* const First = AddFiniteSection(Track);
		UMovieSceneSection* const Second = AddFiniteSection(Track);
		// Holds the replaced transactor alive while the test buffer is installed.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSequenceStructureExtensionsTests", "GroupSections", "Group sections"));
			UMovieSceneSequenceExtensions::GroupSections(Sequence.Get(), { First, Second });
		}

		TestEqual(TEXT("Grouped"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), First).Num(), 2);
		TestTrue(TEXT("Undo group"), GEditor->UndoTransaction());
		TestTrue(TEXT("Group undone"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), First).IsEmpty());
		TestTrue(TEXT("Redo group"), GEditor->RedoTransaction());
		TestEqual(TEXT("Group redone"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), First).Num(), 2);
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSequenceStructureExtensionsTests", "UngroupSection", "Ungroup section"));
			UMovieSceneSequenceExtensions::UngroupSection(Sequence.Get(), First);
		}

		TestTrue(TEXT("Ungrouped"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), Second).IsEmpty());
		TestTrue(TEXT("Undo ungroup"), GEditor->UndoTransaction());
		TestEqual(TEXT("Ungroup undone"), UMovieSceneSequenceExtensions::GetSectionGroup(Sequence.Get(), Second).Num(), 2);
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("rejects hidden-asset reads and writes") : TEXT("allows read-only-asset reads but rejects writes"), [this, bHidden]()
		{
			UE::SequencerScripting::Tests::FSequenceStructureAssetFixture Restricted;
			TestNotNull(TEXT("Fixture track"), Restricted.Track);
			TestNotNull(TEXT("Fixture folder"), Restricted.Folder);
			TestEqual(TEXT("Fixture marker"), Restricted.MarkerIndex, 0);
			Restricted.Sequence->GetMovieScene()->SetPlaybackRangeLocked(true);
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? IAssetTools::Get().GetFolderPermissionList()
				: IAssetTools::Get().GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
			Restricted.Package->SetDirtyFlag(false);
			using namespace UE::SequencerScripting::Tests;
			const TCHAR* Diagnostic = bHidden ? TEXT("The owning asset is not visible in this editor") : TEXT("The owning asset is read-only in this editor");
			TArray<UMovieSceneTrack*> Tracks;
			TArray<FMovieSceneBindingProxy> Bindings;
			FMovieSceneBindingProxy Found;
			TArray<UMovieSceneFolder*> Folders;
			TArray<FMovieSceneMarkedFrame> Markers;
			int32 MarkerIndex = INDEX_NONE;
			bool bPlaybackRangeLocked = false;
			const TArray<FString> ReadErrors = CaptureScriptErrors([&]()
			{
				Tracks = UMovieSceneSequenceExtensions::GetTracks(Restricted.Sequence.Get());
				Bindings = UMovieSceneSequenceExtensions::GetBindings(Restricted.Sequence.Get());
				Found = UMovieSceneSequenceExtensions::FindBindingByName(Restricted.Sequence.Get(), Restricted.BindingName);
				Folders = UMovieSceneSequenceExtensions::GetRootFoldersInSequence(Restricted.Sequence.Get());
				Markers = UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(Restricted.Sequence.Get(), EMovieSceneTimeUnit::TickResolution);
				MarkerIndex = UMovieSceneSequenceExtensions::FindMarkedFrameByLabel(Restricted.Sequence.Get(), TEXT("OriginalMarker"));
				bPlaybackRangeLocked = UMovieSceneSequenceExtensions::IsPlaybackRangeLocked(Restricted.Sequence.Get());
			});
			TestEqual(TEXT("Read errors"), ReadErrors.Num(), bHidden ? 7 : 0);
			TestTrue(TEXT("Hidden read diagnostic"), AllErrorsContain(ReadErrors, Diagnostic));
			TestEqual(TEXT("Playback range lock readable"), bPlaybackRangeLocked, !bHidden);
			TestEqual(TEXT("Track readable"), Tracks.Contains(Restricted.Track), !bHidden);
			TestEqual(TEXT("Binding readable"), Bindings.Num(), bHidden ? 0 : 1);
			TestEqual(TEXT("Named binding readable"), Found.BindingID.IsValid(), !bHidden);
			TestEqual(TEXT("Folder readable"), Folders.Contains(Restricted.Folder), !bHidden);
			TestEqual(TEXT("Marker readable"), Markers.Num(), bHidden ? 0 : 1);
			TestEqual(TEXT("Marker lookup"), MarkerIndex, bHidden ? INDEX_NONE : 0);
			const TArray<FString> WriteErrors = CaptureScriptErrors([&]()
			{
				TestNull(TEXT("AddTrack denied"), UMovieSceneSequenceExtensions::AddTrack(Restricted.Sequence.Get(), UMovieSceneBoolTrack::StaticClass()));
				TestFalse(TEXT("RemoveTrack denied"), UMovieSceneSequenceExtensions::RemoveTrack(Restricted.Sequence.Get(), Restricted.Track));
				TestNull(TEXT("AddRootFolder denied"), UMovieSceneSequenceExtensions::AddRootFolderToSequence(Restricted.Sequence.Get(), TEXT("Blocked")));
				UMovieSceneSequenceExtensions::RemoveRootFolderFromSequence(Restricted.Sequence.Get(), Restricted.Folder);
				TestEqual(TEXT("AddMarker denied"), UMovieSceneSequenceExtensions::AddMarkedFrameRangeToSequence(
					Restricted.Sequence.Get(), FFrameNumber(60), FFrameNumber(60), EMovieSceneTimeUnit::TickResolution,
					TEXT("Blocked")), INDEX_NONE);
				UMovieSceneSequenceExtensions::DeleteMarkedFrame(Restricted.Sequence.Get(), Restricted.MarkerIndex);
				UMovieSceneSequenceExtensions::DeleteMarkedFrames(Restricted.Sequence.Get());
				UMovieSceneSequenceExtensions::SetPlaybackRangeLocked(Restricted.Sequence.Get(), false);
			});
			TestEqual(TEXT("Write errors"), WriteErrors.Num(), 8);
			TestTrue(TEXT("Asset policy write diagnostic"), AllErrorsContain(WriteErrors, Diagnostic));
			TestTrue(TEXT("Playback range lock retained"), Restricted.Sequence->GetMovieScene()->IsPlaybackRangeLocked());
			TestTrue(TEXT("Track retained"), Restricted.Sequence->GetMovieScene()->GetTracks().Contains(Restricted.Track));
			TestTrue(TEXT("Folder retained"), Restricted.Sequence->GetMovieScene()->GetRootFolders().Contains(Restricted.Folder));
			TestEqual(TEXT("Marker retained"), Restricted.Sequence->GetMovieScene()->GetMarkedFrames().Num(), 1);
			TestFalse(TEXT("Denied writes leave package clean"), Restricted.Package->IsDirty());
		});
	}
	It("finds bindings by tag and treats a missing tag as an empty result", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FMovieSceneBindingProxy First(Scene->AddPossessable(TEXT("First"), AStaticMeshActor::StaticClass()), Sequence.Get());
		const FMovieSceneBindingProxy Second(Scene->AddPossessable(TEXT("Second"), AStaticMeshActor::StaticClass()), Sequence.Get());
		UMovieSceneBindingTagExtensions::TagBinding(First, "Hero");
		UMovieSceneBindingTagExtensions::TagBinding(Second, "Hero");
		UMovieSceneBindingTagExtensions::TagBinding(Second, "Solo");
		FMovieSceneObjectBindingID Single;
		FMovieSceneObjectBindingID SoloSingle;
		FMovieSceneObjectBindingID MissingSingle;
		TArray<FMovieSceneObjectBindingID> Hero;
		TArray<FMovieSceneObjectBindingID> Solo;
		TArray<FMovieSceneObjectBindingID> Missing;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
		{
			Single = UMovieSceneSequenceExtensions::FindBindingByTag(Sequence.Get(), "Hero");
			SoloSingle = UMovieSceneSequenceExtensions::FindBindingByTag(Sequence.Get(), "Solo");
			MissingSingle = UMovieSceneSequenceExtensions::FindBindingByTag(Sequence.Get(), "Missing");
			Hero = UMovieSceneSequenceExtensions::FindBindingsByTag(Sequence.Get(), "Hero");
			Solo = UMovieSceneSequenceExtensions::FindBindingsByTag(Sequence.Get(), "Solo");
			Missing = UMovieSceneSequenceExtensions::FindBindingsByTag(Sequence.Get(), "Missing");
		});
		TestEqual(TEXT("Hits and misses raise nothing"), Errors.Num(), 0);
		if (!TestEqual(TEXT("Both tagged bindings returned"), Hero.Num(), 2))
		{
			return;
		}
		TestTrue(TEXT("First binding returned"), Hero.ContainsByPredicate([&First](const FMovieSceneObjectBindingID& ID) { return ID.GetGuid() == First.BindingID; }));
		TestTrue(TEXT("Second binding returned"), Hero.ContainsByPredicate([&Second](const FMovieSceneObjectBindingID& ID) { return ID.GetGuid() == Second.BindingID; }));
		TestTrue(TEXT("Single lookup returns the first stored ID"), Single == Hero[0]);
		TestEqual(TEXT("Unique tag count"), Solo.Num(), 1);
		TestEqual(TEXT("Unique tag GUID"), SoloSingle.GetGuid(), Second.BindingID);
		TestTrue(TEXT("Missing tag yields no bindings"), Missing.IsEmpty());
		TestFalse(TEXT("Missing tag yields an invalid ID"), MissingSingle.IsValid());
	});

	It("rejects empty tag names when finding bindings by tag", [this]()
	{
		FMovieSceneObjectBindingID Single;
		TArray<FMovieSceneObjectBindingID> Many;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
		{
			Single = UMovieSceneSequenceExtensions::FindBindingByTag(Sequence.Get(), NAME_None);
			Many = UMovieSceneSequenceExtensions::FindBindingsByTag(Sequence.Get(), NAME_None);
		});
		TestEqual(TEXT("One error per call"), Errors.Num(), 2);
		TestTrue(TEXT("Empty tag diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("Tag name is empty")));
		TestFalse(TEXT("Single result invalid"), Single.IsValid());
		TestTrue(TEXT("List result empty"), Many.IsEmpty());
	});

	It("reports a null sequence when finding bindings by tag", [this]()
	{
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			TestFalse(TEXT("Single result invalid"), UMovieSceneSequenceExtensions::FindBindingByTag(nullptr, "Hero").IsValid());
			TestTrue(TEXT("List result empty"), UMovieSceneSequenceExtensions::FindBindingsByTag(nullptr, "Hero").IsEmpty());
		});
		TestEqual(TEXT("One error per call"), Errors.Num(), 2);
		TestTrue(TEXT("Null sequence diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("on a null sequence")));
	});

	It("returns local and portable binding IDs and reports unusable portable arguments", [this]()
	{
		const FMovieSceneBindingProxy Proxy(Sequence->GetMovieScene()->AddPossessable(TEXT("Bound"), AStaticMeshActor::StaticClass()), Sequence.Get());
		TestEqual(TEXT("Local binding ID"), UMovieSceneSequenceExtensions::GetBindingID(Sequence.Get(), Proxy).GetGuid(), Proxy.BindingID);
		TestEqual(TEXT("Portable ID within one sequence"),
			UMovieSceneSequenceExtensions::GetPortableBindingID(Sequence.Get(), Sequence.Get(), Proxy).GetGuid(), Proxy.BindingID);
		using namespace UE::SequencerScripting::Tests;
		const TArray<FString> Errors = CaptureScriptErrors([&]()
		{
			TestFalse(TEXT("Null root"), UMovieSceneSequenceExtensions::GetPortableBindingID(nullptr, Sequence.Get(), Proxy).IsValid());
			TestFalse(TEXT("Null destination"), UMovieSceneSequenceExtensions::GetPortableBindingID(Sequence.Get(), nullptr, Proxy).IsValid());
			TestFalse(TEXT("Binding without sequence"), UMovieSceneSequenceExtensions::GetPortableBindingID(Sequence.Get(), Sequence.Get(), FMovieSceneBindingProxy()).IsValid());
			TestFalse(TEXT("Root without sub-sequences"), UMovieSceneSequenceExtensions::GetPortableBindingID(Sequence.Get(), OtherSequence.Get(), Proxy).IsValid());
		});
		TestEqual(TEXT("One error per unusable call"), Errors.Num(), 4);
		if (Errors.Num() == 4)
		{
			TestTrue(TEXT("Null root diagnostic"), Errors[0].Contains(TEXT("Invalid sequence specified")));
			TestTrue(TEXT("Null destination diagnostic"), Errors[1].Contains(TEXT("Invalid sequence specified")));
			TestTrue(TEXT("Missing binding sequence diagnostic"), Errors[2].Contains(TEXT("Invalid sequence specified")));
			TestTrue(TEXT("Hierarchy diagnostic"), Errors[3].Contains(TEXT("does not have any sub-sequences")));
		}
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("rejects hidden-asset reads and writes on the remaining sequence accessors") : TEXT("allows read-only-asset reads but rejects writes on the remaining sequence accessors"), [this, bHidden]()
		{
			using namespace UE::SequencerScripting::Tests;
			FSequenceStructureAssetFixture Restricted;
			UMovieSceneSequence* Target = Restricted.Sequence.Get();
			const FGuid BindingGuid = Restricted.Sequence->GetMovieScene()->GetPossessable(0).GetGuid();
			const FMovieSceneBindingProxy Proxy(BindingGuid, Target);
			UMovieSceneBindingTagExtensions::TagBinding(Proxy, "Original");
			Restricted.Sequence->GetMovieScene()->SetGloballyShowMarkedFrames(true);
			UMovieSceneSection* const First = AddFiniteSection(Restricted.Track);
			UMovieSceneSection* const Second = AddFiniteSection(Restricted.Track);
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? IAssetTools::Get().GetFolderPermissionList()
				: IAssetTools::Get().GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
			Restricted.Package->SetDirtyFlag(false);
			const TCHAR* Diagnostic = bHidden ? TEXT("The owning asset is not visible in this editor") : TEXT("The owning asset is read-only in this editor");
			const EMovieSceneTimeUnit Ticks = EMovieSceneTimeUnit::TickResolution;
			const TArray<TFunction<void()>> Reads = {
				[Target, BindingGuid]() { UMovieSceneSequenceExtensions::FindBindingById(Target, BindingGuid); },
				[Target]() { UMovieSceneSequenceExtensions::FindBindingByTag(Target, "Original"); },
				[Target]() { UMovieSceneSequenceExtensions::FindBindingsByTag(Target, "Original"); },
				[Target]() { UMovieSceneSequenceExtensions::GetSpawnables(Target); },
				[Target]() { UMovieSceneSequenceExtensions::GetPossessables(Target); },
				[Target]() { UMovieSceneSequenceExtensions::FindTracksByType(Target, UMovieSceneBoolTrack::StaticClass()); },
				[Target]() { UMovieSceneSequenceExtensions::FindTracksByExactType(Target, UMovieSceneBoolTrack::StaticClass()); },
				[Target, Proxy]() { UMovieSceneSequenceExtensions::GetBindingID(Target, Proxy); },
				[Target, Proxy]() { UMovieSceneSequenceExtensions::GetPortableBindingID(Target, Target, Proxy); },
				[Target, Ticks]() { UMovieSceneSequenceExtensions::FindMarkedFrameByFrameNumberInSequence(Target, FFrameNumber(50), Ticks); },
				[Target, Ticks]() { UMovieSceneSequenceExtensions::FindSingleMarkedFrame(Target, FFrameNumber(50), Ticks); },
				[Target, Ticks]() { UMovieSceneSequenceExtensions::FindNextMarkedFrameInSequence(Target, FFrameNumber(0), true, Ticks); },
				[Target]() { UMovieSceneSequenceExtensions::AreMarkedFramesLocked(Target); },
				[Target]() { UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(Target); },
				[Target]() { UMovieSceneSequenceExtensions::IsReadOnly(Target); },
				[Target, First]() { UMovieSceneSequenceExtensions::GetSectionGroup(Target, First); },
				[Target]() { UMovieSceneSequenceExtensions::GetSectionGroups(Target); },
			};
			const TArray<TFunction<void()>> Writes = {
				[Target]() { UMovieSceneSequenceExtensions::AddPossessable(Target, Target); },
				[Target, First, Second]() { UMovieSceneSequenceExtensions::GroupSections(Target, { First, Second }); },
				[Target, First]() { UMovieSceneSequenceExtensions::UngroupSection(Target, First); },
				[Target]() { UMovieSceneSequenceExtensions::AddEmptyBinding(Target); },
				[Target, Ticks]() { UMovieSceneSequenceExtensions::AddMarkedFrameToSequence(Target, FMovieSceneMarkedFrame(FFrameNumber(70), FFrameNumber(70)), Ticks); },
				[Target, Ticks]() { UMovieSceneSequenceExtensions::SetMarkedFrameRange(Target, 0, FFrameNumber(60), FFrameNumber(60), Ticks); },
				[Target]() { UMovieSceneSequenceExtensions::SetMarkedFrameComment(Target, 0, TEXT("Blocked")); },
				[Target]() { UMovieSceneSequenceExtensions::SetMarkedFrameColor(Target, 0, FLinearColor::Red); },
				[Target, Ticks]()
				{
					PRAGMA_DISABLE_DEPRECATION_WARNINGS
					UMovieSceneSequenceExtensions::SetMarkedFrameInSequence(Target, 0, FFrameNumber(70), Ticks);
					PRAGMA_ENABLE_DEPRECATION_WARNINGS
				},
				[Target]() { UMovieSceneSequenceExtensions::SortMarkedFrames(Target); },
				[Target]() { UMovieSceneSequenceExtensions::SetMarkedFramesLocked(Target, true); },
				[Target]() { UMovieSceneSequenceExtensions::SetMarkedFramesShownGlobally(Target, true); },
				[Target]() { UMovieSceneSequenceExtensions::ClearMarkedFramesShownGlobally(Target); },
				[Target]() { UMovieSceneSequenceExtensions::SetReadOnly(Target, true); },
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
			const UMovieScene* Scene = Restricted.Sequence->GetMovieScene();
			TestEqual(TEXT("Bindings unchanged"), Scene->GetPossessableCount(), 1);
			TestEqual(TEXT("Spawnables unchanged"), Scene->GetSpawnableCount(), 0);
			if (TestEqual(TEXT("Marker unchanged"), Scene->GetMarkedFrames().Num(), 1))
			{
				TestEqual(TEXT("Marker label"), Scene->GetMarkedFrames()[0].Label, FString(TEXT("OriginalMarker")));
				TestEqual(TEXT("Marker frame"), Scene->GetMarkedFrames()[0].GetStartFrame().Value, 50);
			}
			TestFalse(TEXT("Marker lock unchanged"), Scene->AreMarkedFramesLocked());
			TestTrue(TEXT("Global mark visibility unchanged"), Scene->GetGloballyShowMarkedFrames());
			TestFalse(TEXT("Scene read-only state unchanged"), Scene->IsReadOnly());
			TestFalse(TEXT("Sections stay ungrouped"), Scene->IsSectionInGroup(*First));
			TestFalse(TEXT("Denied writes leave package clean"), Restricted.Package->IsDirty());
		});
	}
	It("adds, edits, finds, locks, shows globally and deletes marked frames with exact frames and fields", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieSceneSequence* Target = Sequence.Get();
		const EMovieSceneTimeUnit Ticks = EMovieSceneTimeUnit::TickResolution;
		UMovieSceneSequenceExtensions::SetDisplayRate(Target, FFrameRate(30, 1));
		UMovieSceneSequenceExtensions::SetTickResolution(Target, FFrameRate(24000, 1));
		TestEqual(TEXT("Later mark is first added"), UMovieSceneSequenceExtensions::AddMarkedFrameRangeToSequence(Target, FFrameNumber(2000), FFrameNumber(2000), Ticks, TEXT("Second")), 0);
		TestEqual(TEXT("Earlier mark sorts to the front"), UMovieSceneSequenceExtensions::AddMarkedFrameRangeToSequence(Target, FFrameNumber(1000), FFrameNumber(1500), Ticks, TEXT("First")), 0);
		TArray<FMovieSceneMarkedFrame> Marks = UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(Target, Ticks);
		if (!TestEqual(TEXT("Two marks"), Marks.Num(), 2))
		{
			return;
		}
		TestEqual(TEXT("First label"), Marks[0].Label, FString(TEXT("First")));
		TestEqual(TEXT("First start"), Marks[0].GetStartFrame().Value, 1000);
		TestEqual(TEXT("First end"), Marks[0].GetEndFrame().Value, 1500);
		TestEqual(TEXT("Second label"), Marks[1].Label, FString(TEXT("Second")));
		TestEqual(TEXT("Second start"), Marks[1].GetStartFrame().Value, 2000);
		TestEqual(TEXT("Label lookup"), UMovieSceneSequenceExtensions::FindMarkedFrameByLabel(Target, TEXT("Second")), 1);
		TestEqual(TEXT("Missing label lookup"), UMovieSceneSequenceExtensions::FindMarkedFrameByLabel(Target, TEXT("Missing")), INDEX_NONE);
		TestEqual(TEXT("Frame lookup"), UMovieSceneSequenceExtensions::FindMarkedFrameByFrameNumberInSequence(Target, FFrameNumber(2000), Ticks), 1);
		TestEqual(TEXT("Single-frame lookup"), UMovieSceneSequenceExtensions::FindSingleMarkedFrame(Target, FFrameNumber(2000), Ticks), 1);

		UMovieSceneSequenceExtensions::SetMarkedFrameRange(Target, 1, FFrameNumber(3000), FFrameNumber(3500), Ticks);
		UMovieSceneSequenceExtensions::SetMarkedFrameComment(Target, 1, TEXT("Note"));
		UMovieSceneSequenceExtensions::SetMarkedFrameColor(Target, 1, FLinearColor::Red);
		Marks = UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(Target, Ticks);
		TestEqual(TEXT("Edited start"), Marks[1].GetStartFrame().Value, 3000);
		TestEqual(TEXT("Edited end"), Marks[1].GetEndFrame().Value, 3500);
		TestEqual(TEXT("Edited comment"), Marks[1].Comment, FString(TEXT("Note")));
		TestTrue(TEXT("Edited color enabled"), Marks[1].bUseCustomColor);
		TestTrue(TEXT("Edited color"), Marks[1].CustomColor == FLinearColor::Red);
		TestEqual(TEXT("Unedited mark start"), Marks[0].GetStartFrame().Value, 1000);
		TestTrue(TEXT("Unedited mark has no custom color"), !Marks[0].bUseCustomColor);

		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		UMovieSceneSequenceExtensions::SetMarkedFrameInSequence(Target, 1, FFrameNumber(4000), Ticks);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
		Marks = UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(Target, Ticks);
		TestEqual(TEXT("Moved start"), Marks[1].GetStartFrame().Value, 4000);
		TestEqual(TEXT("Moved range keeps its length"), Marks[1].GetEndFrame().Value, 4500);

		TestEqual(TEXT("Display-rate frame is converted to ticks and sorted"),
			UMovieSceneSequenceExtensions::AddMarkedFrameToSequence(Target, FMovieSceneMarkedFrame(FFrameNumber(30), FFrameNumber(30)), EMovieSceneTimeUnit::DisplayRate), 2);
		Marks = UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(Target, Ticks);
		TestEqual(TEXT("Three marks"), Marks.Num(), 3);
		TestEqual(TEXT("Converted frame"), Marks[2].GetStartFrame().Value, 24000);
		UMovieSceneSequenceExtensions::SortMarkedFrames(Target);
		Marks = UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(Target, Ticks);
		TestTrue(TEXT("Marks stay ordered by start"), Marks[0].GetStartFrame() <= Marks[1].GetStartFrame() && Marks[1].GetStartFrame() <= Marks[2].GetStartFrame());

		UMovieSceneSequenceExtensions::SetMarkedFramesLocked(Target, true);
		TestTrue(TEXT("Marks locked"), UMovieSceneSequenceExtensions::AreMarkedFramesLocked(Target));
		TestTrue(TEXT("Stored lock"), Sequence->GetMovieScene()->AreMarkedFramesLocked());
		UMovieSceneSequenceExtensions::SetMarkedFramesLocked(Target, false);
		TestFalse(TEXT("Marks unlocked"), UMovieSceneSequenceExtensions::AreMarkedFramesLocked(Target));

		TestFalse(TEXT("Marks hidden globally by default"), UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(Target));
		UMovieSceneSequenceExtensions::SetMarkedFramesShownGlobally(Target, true);
		TestTrue(TEXT("Marks shown globally"), UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(Target));
		TestTrue(TEXT("Stored global visibility"), Sequence->GetMovieScene()->GetGloballyShowMarkedFrames());
		UMovieSceneSequenceExtensions::SetMarkedFramesShownGlobally(Target, false);
		TestFalse(TEXT("Marks hidden globally"), UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(Target));

		UMovieSceneSequenceExtensions::DeleteMarkedFrame(Target, 1);
		Marks = UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(Target, Ticks);
		TestEqual(TEXT("One mark deleted"), Marks.Num(), 2);
		TestEqual(TEXT("Deleted mark is gone"), UMovieSceneSequenceExtensions::FindMarkedFrameByLabel(Target, TEXT("Second")), INDEX_NONE);
		TestEqual(TEXT("Neighbor kept"), UMovieSceneSequenceExtensions::FindMarkedFrameByLabel(Target, TEXT("First")), 0);
		UMovieSceneSequenceExtensions::DeleteMarkedFrame(Target, 99);
		TestEqual(TEXT("Out-of-range delete changes nothing"), UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(Target, Ticks).Num(), 2);
		UMovieSceneSequenceExtensions::DeleteMarkedFrames(Target);
		TestTrue(TEXT("All marks deleted"), UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(Target, Ticks).IsEmpty());
	});

	It("clears global mark visibility across a hierarchy and leaves it untouched when a sub-sequence is hidden", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieSceneSubTrack* const SubTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneSubTrack>();
		SubTrack->AddSequence(OtherSequence.Get(), FFrameNumber(0), 100);
		UMovieSceneSequenceExtensions::SetMarkedFramesShownGlobally(Sequence.Get(), true);
		UMovieSceneSequenceExtensions::SetMarkedFramesShownGlobally(OtherSequence.Get(), true);
		UMovieSceneSequenceExtensions::ClearMarkedFramesShownGlobally(Sequence.Get());
		TestFalse(TEXT("Root cleared"), UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(Sequence.Get()));
		TestFalse(TEXT("Sub-sequence cleared"), UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(OtherSequence.Get()));

		FSequenceStructureAssetFixture Hidden;
		SubTrack->AddSequence(Hidden.Sequence.Get(), FFrameNumber(100), 100);
		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Hidden.Owner, Hidden.FolderPath);
		UMovieSceneSequenceExtensions::SetMarkedFramesShownGlobally(Sequence.Get(), true);
		Hidden.Sequence->GetMovieScene()->SetGloballyShowMarkedFrames(true);
		Hidden.Package->SetDirtyFlag(false);
		const TArray<FString> Errors = CaptureScriptErrors([this]()
		{
			UMovieSceneSequenceExtensions::ClearMarkedFramesShownGlobally(Sequence.Get());
		});
		TestTrue(TEXT("Hidden sub-sequence raises"), IsSingleError(Errors, TEXT("The owning asset is not visible in this editor")));
		TestTrue(TEXT("Raise names the hidden sub-sequence"), Errors.Num() == 1 && Errors[0].Contains(Hidden.Sequence->GetPathName()));
		TestTrue(TEXT("Root untouched"), UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(Sequence.Get()));
		TestTrue(TEXT("Hidden sub-sequence untouched"), Hidden.Sequence->GetMovieScene()->GetGloballyShowMarkedFrames());
		TestFalse(TEXT("Denied clear leaves package clean"), Hidden.Package->IsDirty());
	});

	It("skips a read-only sub-sequence whose marks are already hidden when clearing a hierarchy", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		FSequenceStructureAssetFixture ReadOnly;
		UMovieSceneSubTrack* const SubTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneSubTrack>();
		SubTrack->AddSequence(ReadOnly.Sequence.Get(), FFrameNumber(0), 100);
		IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(ReadOnly.Owner, ReadOnly.FolderPath);
		UMovieSceneSequenceExtensions::SetMarkedFramesShownGlobally(Sequence.Get(), true);
		ReadOnly.Package->SetDirtyFlag(false);
		TestTrue(TEXT("Clear succeeds"), CaptureScriptErrors([this]()
		{
			UMovieSceneSequenceExtensions::ClearMarkedFramesShownGlobally(Sequence.Get());
		}).IsEmpty());
		TestFalse(TEXT("Root cleared"), UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(Sequence.Get()));
		TestFalse(TEXT("Read-only sub-sequence still hidden"), ReadOnly.Sequence->GetMovieScene()->GetGloballyShowMarkedFrames());
		TestFalse(TEXT("Read-only package untouched"), ReadOnly.Package->IsDirty());
	});

	It("looks up tracks by type and bindings by GUID and toggles playback-range lock and read-only state", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		UMovieSceneTrack* BoolTrack = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		UMovieSceneTrack* Cut = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneCameraCutTrack::StaticClass());
		const TArray<UMovieSceneTrack*> Derived = UMovieSceneSequenceExtensions::FindTracksByType(Sequence.Get(), UMovieSceneTrack::StaticClass());
		TestEqual(TEXT("Base lookup finds root tracks and the camera cut"), Derived.Num(), 2);
		TestTrue(TEXT("Base lookup includes the bool track"), Derived.Contains(BoolTrack));
		TestTrue(TEXT("Base lookup includes the camera cut"), Derived.Contains(Cut));
		const TArray<UMovieSceneTrack*> Exact = UMovieSceneSequenceExtensions::FindTracksByExactType(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
		TestEqual(TEXT("Exact lookup count"), Exact.Num(), 1);
		TestTrue(TEXT("Exact lookup identity"), Exact.Contains(BoolTrack));
		TestTrue(TEXT("Abstract base is not an exact match"), UMovieSceneSequenceExtensions::FindTracksByExactType(Sequence.Get(), UMovieSceneTrack::StaticClass()).IsEmpty());
		TestEqual(TEXT("Camera-cut lookup"), UMovieSceneSequenceExtensions::FindTracksByType(Sequence.Get(), UMovieSceneCameraCutTrack::StaticClass()).Num(), 1);

		const FGuid BindingGuid = Scene->AddPossessable(TEXT("Bound"), AStaticMeshActor::StaticClass());
		const FMovieSceneBindingProxy Found = UMovieSceneSequenceExtensions::FindBindingById(Sequence.Get(), BindingGuid);
		TestEqual(TEXT("Found GUID"), Found.BindingID, BindingGuid);
		TestEqual(TEXT("Found sequence"), Found.Sequence.Get(), static_cast<UMovieSceneSequence*>(Sequence.Get()));
		TestFalse(TEXT("Unknown GUID yields an invalid proxy"), UMovieSceneSequenceExtensions::FindBindingById(Sequence.Get(), FGuid::NewGuid()).BindingID.IsValid());

		TestFalse(TEXT("Initially unlocked"), UMovieSceneSequenceExtensions::IsPlaybackRangeLocked(Sequence.Get()));
		UMovieSceneSequenceExtensions::SetPlaybackRangeLocked(Sequence.Get(), true);
		TestTrue(TEXT("Lock read back"), UMovieSceneSequenceExtensions::IsPlaybackRangeLocked(Sequence.Get()));
		TestTrue(TEXT("Stored lock"), Scene->IsPlaybackRangeLocked());
		UMovieSceneSequenceExtensions::SetPlaybackRangeLocked(Sequence.Get(), false);
		TestFalse(TEXT("Unlock read back"), UMovieSceneSequenceExtensions::IsPlaybackRangeLocked(Sequence.Get()));

		TestFalse(TEXT("Initially writable"), UMovieSceneSequenceExtensions::IsReadOnly(Sequence.Get()));
		UMovieSceneSequenceExtensions::SetReadOnly(Sequence.Get(), true);
		TestTrue(TEXT("Read-only read back"), UMovieSceneSequenceExtensions::IsReadOnly(Sequence.Get()));
		TestTrue(TEXT("Stored read-only state"), Scene->IsReadOnly());
		UMovieSceneSequenceExtensions::SetReadOnly(Sequence.Get(), false);
		TestFalse(TEXT("Writable again"), Scene->IsReadOnly());
	});

	It("sorts marks that were moved out of order into exact frame and label order", [this]()
	{
		UMovieSceneSequence* Target = Sequence.Get();
		const EMovieSceneTimeUnit Ticks = EMovieSceneTimeUnit::TickResolution;
		UMovieSceneSequenceExtensions::AddMarkedFrameRangeToSequence(Target, FFrameNumber(1000), FFrameNumber(1000), Ticks, TEXT("A"));
		UMovieSceneSequenceExtensions::AddMarkedFrameRangeToSequence(Target, FFrameNumber(2000), FFrameNumber(2000), Ticks, TEXT("B"));
		UMovieSceneSequenceExtensions::AddMarkedFrameRangeToSequence(Target, FFrameNumber(3000), FFrameNumber(3000), Ticks, TEXT("C"));
		UMovieSceneSequenceExtensions::SetMarkedFrameRange(Target, 0, FFrameNumber(5000), FFrameNumber(5000), Ticks);
		TArray<FMovieSceneMarkedFrame> Marks = UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(Target, Ticks);
		if (!TestEqual(TEXT("Three marks"), Marks.Num(), 3))
		{
			return;
		}
		TestEqual(TEXT("Edit leaves the stored order unsorted"), Marks[0].Label, FString(TEXT("A")));
		TestEqual(TEXT("Unsorted first frame"), Marks[0].GetStartFrame().Value, 5000);
		UMovieSceneSequenceExtensions::SortMarkedFrames(Target);
		Marks = UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(Target, Ticks);
		TestEqual(TEXT("Sorted count"), Marks.Num(), 3);
		const TCHAR* ExpectedLabels[] = { TEXT("B"), TEXT("C"), TEXT("A") };
		const int32 ExpectedFrames[] = { 2000, 3000, 5000 };
		for (int32 Index = 0; Index < 3; ++Index)
		{
			TestEqual(*FString::Printf(TEXT("Sorted label %d"), Index), Marks[Index].Label, FString(ExpectedLabels[Index]));
			TestEqual(*FString::Printf(TEXT("Sorted frame %d"), Index), Marks[Index].GetStartFrame().Value, ExpectedFrames[Index]);
		}
		TestEqual(TEXT("Label lookup follows the sorted order"), UMovieSceneSequenceExtensions::FindMarkedFrameByLabel(Target, TEXT("A")), 2);
	});

	It("finds the next mark before, at and after each mark in both directions", [this]()
	{
		UMovieSceneSequence* Target = Sequence.Get();
		const EMovieSceneTimeUnit Ticks = EMovieSceneTimeUnit::TickResolution;
		TestEqual(TEXT("No marks yields no result"), UMovieSceneSequenceExtensions::FindNextMarkedFrameInSequence(Target, FFrameNumber(0), true, Ticks), static_cast<int32>(INDEX_NONE));
		for (int32 Frame : { 1000, 2000, 3000 })
		{
			UMovieSceneSequenceExtensions::AddMarkedFrameRangeToSequence(Target, FFrameNumber(Frame), FFrameNumber(Frame), Ticks, FString::Printf(TEXT("M%d"), Frame));
		}
		struct FCase
		{
			int32 Query;
			bool bForward;
			int32 Expected;
		};
		// Forward returns the mark after the last one at or before the query and stays on the final mark;
		// backward returns the mark before the first one at or after the query and stays on the final mark past the end.
		const FCase Cases[] = {
			{ 500, true, 0 }, { 1000, true, 1 }, { 1500, true, 1 }, { 2000, true, 2 }, { 3000, true, 2 }, { 5000, true, 2 },
			{ 500, false, 0 }, { 1000, false, 0 }, { 1500, false, 0 }, { 2000, false, 0 }, { 2500, false, 1 }, { 3000, false, 1 }, { 5000, false, 2 },
		};
		for (const FCase& Case : Cases)
		{
			TestEqual(*FString::Printf(TEXT("Next mark from %d %s"), Case.Query, Case.bForward ? TEXT("forward") : TEXT("backward")),
				UMovieSceneSequenceExtensions::FindNextMarkedFrameInSequence(Target, FFrameNumber(Case.Query), Case.bForward, Ticks), Case.Expected);
		}
	});

	It("binds a real actor as a possessable and a spawnable, lists both, resolves the template and stores the spawnable ID", [this]()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			AddError(TEXT("Expected an editor world"));
			return;
		}
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>();
		if (!TestNotNull(TEXT("Spawned actor"), Actor))
		{
			return;
		}
		UPackage* LevelPackage = World->GetOutermost();
		const bool bLevelWasDirty = LevelPackage->IsDirty();
		ON_SCOPE_EXIT
		{
			if (IsValid(Actor))
			{
				World->DestroyActor(Actor);
			}
			LevelPackage->SetDirtyFlag(bLevelWasDirty);
		};
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!TestNotNull(TEXT("Engine cube mesh"), Cube))
		{
			return;
		}
		Actor->GetStaticMeshComponent()->SetStaticMesh(Cube);
		UMovieScene* Scene = Sequence->GetMovieScene();

		const FMovieSceneBindingProxy Possessable = UMovieSceneSequenceExtensions::AddPossessable(Sequence.Get(), Actor);
		if (!TestTrue(TEXT("Possessable created"), Possessable.BindingID.IsValid()))
		{
			return;
		}
		TestEqual(TEXT("Possessable sequence"), Possessable.Sequence.Get(), static_cast<UMovieSceneSequence*>(Sequence.Get()));
		TestNotNull(TEXT("Possessable stored in the scene"), Scene->FindPossessable(Possessable.BindingID));
		TestEqual(TEXT("Possessed class"), UMovieSceneBindingExtensions::GetPossessedObjectClass(Possessable), AStaticMeshActor::StaticClass());
		TestEqual(TEXT("Binding is idempotent for the same actor"), UMovieSceneSequenceExtensions::AddPossessable(Sequence.Get(), Actor).BindingID, Possessable.BindingID);
		TestTrue(TEXT("Binding resolves to the actor"), UMovieSceneSequenceExtensions::LocateBoundObjects(Sequence.Get(), Possessable, World).Contains(Actor));
		const TArray<FMovieSceneBindingProxy> Possessables = UMovieSceneSequenceExtensions::GetPossessables(Sequence.Get());
		TestEqual(TEXT("One possessable listed"), Possessables.Num(), 1);
		TestTrue(TEXT("Possessable listed"), Possessables.Contains(Possessable));
		TestTrue(TEXT("No spawnables yet"), UMovieSceneSequenceExtensions::GetSpawnables(Sequence.Get()).IsEmpty());

		struct FAddSpawnableParams
		{
			UMovieSceneSequence* Sequence = nullptr;
			UObject* ObjectToSpawn = nullptr;
			FMovieSceneBindingProxy ReturnValue;
		};
		UFunction* AddSpawnableFromInstance = UMovieSceneSequenceExtensions::StaticClass()->FindFunctionByName(TEXT("AddSpawnableFromInstance"));
		if (!TestNotNull(TEXT("AddSpawnableFromInstance reflected"), AddSpawnableFromInstance))
		{
			return;
		}
		const FProperty* ReturnProperty = AddSpawnableFromInstance->GetReturnProperty();
		if (!TestTrue(TEXT("Parameter buffer matches the reflected size"), AddSpawnableFromInstance->ParmsSize == sizeof(FAddSpawnableParams))
			|| !TestNotNull(TEXT("Return property"), ReturnProperty)
			|| !TestTrue(TEXT("Return value offset matches the reflected layout"), ReturnProperty->GetOffset_ForUFunction() == STRUCT_OFFSET(FAddSpawnableParams, ReturnValue)))
		{
			return;
		}
		FAddSpawnableParams Params;
		Params.Sequence = Sequence.Get();
		Params.ObjectToSpawn = Actor;
		UMovieSceneSequenceExtensions::StaticClass()->GetDefaultObject()->ProcessEvent(AddSpawnableFromInstance, &Params);
		const FMovieSceneBindingProxy Spawnable = Params.ReturnValue;
		if (!TestTrue(TEXT("Spawnable created"), Spawnable.BindingID.IsValid()))
		{
			return;
		}
		TestEqual(TEXT("Spawnable sequence"), Spawnable.Sequence.Get(), static_cast<UMovieSceneSequence*>(Sequence.Get()));
		const TArray<FMovieSceneBindingProxy> Spawnables = UMovieSceneSequenceExtensions::GetSpawnables(Sequence.Get());
		TestTrue(TEXT("Spawnable listed"), Spawnables.Contains(Spawnable));
		TestFalse(TEXT("Possessable is not listed as a spawnable"), Spawnables.Contains(Possessable));
		TestFalse(TEXT("Spawnable is not listed as a possessable"), UMovieSceneSequenceExtensions::GetPossessables(Sequence.Get()).Contains(Spawnable));
		UObject* Template = UMovieSceneBindingExtensions::GetObjectTemplate(Spawnable);
		if (TestNotNull(TEXT("Spawnable template"), Template))
		{
			TestTrue(TEXT("Template is a static mesh actor"), Template->IsA<AStaticMeshActor>());
			TestNotEqual(TEXT("Template is not the level actor"), Template, static_cast<UObject*>(Actor));
			const AStaticMeshActor* TemplateActor = Cast<AStaticMeshActor>(Template);
			if (TestNotNull(TEXT("Template actor"), TemplateActor))
			{
				TestTrue(TEXT("Template keeps the actor's mesh"), TemplateActor->GetStaticMeshComponent()->GetStaticMesh() == Cube);
			}
		}

		const FMovieSceneObjectBindingID SpawnableID = UMovieSceneSequenceExtensions::GetBindingID(Sequence.Get(), Spawnable);
		UMovieSceneBindingExtensions::SetSpawnableBindingID(Possessable, SpawnableID);
		const FMovieScenePossessable* Stored = Scene->FindPossessable(Possessable.BindingID);
		if (TestNotNull(TEXT("Possessable still stored"), Stored))
		{
			TestTrue(TEXT("Spawnable binding ID stored"), Stored->GetSpawnableObjectBindingID() == SpawnableID);
			TestEqual(TEXT("Stored ID names the spawnable"), Stored->GetSpawnableObjectBindingID().GetGuid(), Spawnable.BindingID);
		}
	});

	It("judges an object that is not an asset by its own package path and re-evaluates it as policy changes within a frame", [this]()
	{
		using namespace UE::SequencerScripting;
		const FName Owner(*FGuid::NewGuid().ToString());
		const FString FolderPath = FString::Printf(TEXT("/Game/Automation/NonAssetPermissions/%s"), *Owner.ToString());
		const TStrongObjectPtr<UPackage> Package(CreatePackage(*(FolderPath + TEXT("/Package"))));
		const TStrongObjectPtr<UMovieSceneFolder> Folder(NewObject<UMovieSceneFolder>(Package.Get()));
		ON_SCOPE_EXIT
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			Package->ClearPackageFlags(PKG_Cooked);
			Package->SetDirtyFlag(false);
		};
		if (!TestFalse(TEXT("Fixture is not an asset"), Folder->IsAsset()))
		{
			return;
		}
		FString Error;
		const uint64 Frame = GFrameCounter;
		TestTrue(TEXT("Visible and writable by default"), IsObjectAccessibleForScripting(Folder.Get(), true, Error));
		TestTrue(TEXT("No error by default"), Error.IsEmpty());
		TestTrue(TEXT("Repeated call gives the same result"), IsObjectAccessibleForScripting(Folder.Get(), true, Error));

		IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(Owner, FolderPath);
		TestTrue(TEXT("Read-only package still readable"), IsObjectAccessibleForScripting(Folder.Get(), false, Error));
		TestFalse(TEXT("Read-only package rejects writes in the same frame"), IsObjectAccessibleForScripting(Folder.Get(), true, Error));
		TestEqual(TEXT("Read-only diagnostic"), Error, FString(TEXT("The owning asset is read-only in this editor")));
		FString RepeatedError;
		TestFalse(TEXT("Repeated denied call gives the same result"), IsObjectAccessibleForScripting(Folder.Get(), true, RepeatedError));
		TestEqual(TEXT("Repeated denied call gives the same diagnostic"), RepeatedError, Error);

		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Owner, FolderPath);
		TestFalse(TEXT("Hidden package rejects reads in the same frame"), IsObjectAccessibleForScripting(Folder.Get(), false, Error));
		TestEqual(TEXT("Visibility diagnostic"), Error, FString(TEXT("The owning asset is not visible in this editor")));

		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
		IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Owner);
		TestTrue(TEXT("Removing the deny entries allows reads again in the same frame"), IsObjectAccessibleForScripting(Folder.Get(), false, Error));
		TestTrue(TEXT("Removing the deny entries allows writes again in the same frame"), IsObjectAccessibleForScripting(Folder.Get(), true, Error));
		TestTrue(TEXT("Every call above ran in one frame"), GFrameCounter == Frame);

		Package->SetPackageFlags(PKG_Cooked);
		TestFalse(TEXT("A package flagged cooked is read-only"), IsObjectAccessibleForScripting(Folder.Get(), true, Error));
		Package->ClearPackageFlags(PKG_Cooked);
		TestTrue(TEXT("Clearing the cooked flag allows writes"), IsObjectAccessibleForScripting(Folder.Get(), true, Error));
	});

	It("evaluates a moved object by its new package path", [this]()
	{
		using namespace UE::SequencerScripting;
		const FName Owner(*FGuid::NewGuid().ToString());
		const FString RootPath = FString::Printf(TEXT("/Game/Automation/MovedPermissions/%s"), *Owner.ToString());
		const FString HiddenPath = RootPath + TEXT("/Hidden");
		const TStrongObjectPtr<UPackage> OpenPackage(CreatePackage(*(RootPath + TEXT("/Open/Package"))));
		const TStrongObjectPtr<UPackage> HiddenPackage(CreatePackage(*(HiddenPath + TEXT("/Package"))));
		const TStrongObjectPtr<UMovieSceneFolder> Folder(NewObject<UMovieSceneFolder>(OpenPackage.Get(), TEXT("MovedFolder")));
		ON_SCOPE_EXIT
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			OpenPackage->SetDirtyFlag(false);
			HiddenPackage->SetDirtyFlag(false);
		};
		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Owner, HiddenPath);
		FString Error;
		TestTrue(TEXT("Object in the open package is visible"), IsObjectAccessibleForScripting(Folder.Get(), false, Error));
		TestTrue(TEXT("Move into the hidden package"), Folder->Rename(TEXT("MovedFolder"), HiddenPackage.Get(), REN_DontCreateRedirectors | REN_NonTransactional));
		TestFalse(TEXT("Moved object is judged by its new package in the same frame"), IsObjectAccessibleForScripting(Folder.Get(), false, Error));
		TestEqual(TEXT("Moved object diagnostic"), Error, FString(TEXT("The owning asset is not visible in this editor")));
	});


	It("lists and toggles single sequence flags", [this]()
	{
		Sequence->SetSequenceFlags(EMovieSceneSequenceFlags::None);
		TestTrue(TEXT("No flags"), UMovieSceneSequenceExtensions::GetSequenceFlags(Sequence.Get()).IsEmpty());

		UMovieSceneSequenceExtensions::SetSequenceFlag(Sequence.Get(), EMovieSceneSequenceFlags::Volatile, true);
		UMovieSceneSequenceExtensions::SetSequenceFlag(Sequence.Get(), EMovieSceneSequenceFlags::LoopCuts, true);
		TestTrue(TEXT("Native flags"), Sequence->GetFlags() == (EMovieSceneSequenceFlags::Volatile | EMovieSceneSequenceFlags::LoopCuts));
		const TArray<EMovieSceneSequenceFlags> Flags = UMovieSceneSequenceExtensions::GetSequenceFlags(Sequence.Get());
		TestEqual(TEXT("One entry per flag"), Flags.Num(), 2);
		TestTrue(TEXT("Volatile listed"), Flags.Contains(EMovieSceneSequenceFlags::Volatile));
		TestTrue(TEXT("Loop cuts listed"), Flags.Contains(EMovieSceneSequenceFlags::LoopCuts));

		UMovieSceneSequenceExtensions::SetSequenceFlag(Sequence.Get(), EMovieSceneSequenceFlags::Volatile, false);
		TestTrue(TEXT("Volatile cleared alone"), Sequence->GetFlags() == EMovieSceneSequenceFlags::LoopCuts);

		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneSequenceExtensions::SetSequenceFlag(Sequence.Get(), EMovieSceneSequenceFlags::None, true);
			UMovieSceneSequenceExtensions::SetSequenceFlag(Sequence.Get(), EMovieSceneSequenceFlags::Volatile | EMovieSceneSequenceFlags::DynamicWeighting, true);
		});
		TestEqual(TEXT("Empty and combined flags rejected"), Errors.Num(), 2);
		TestTrue(TEXT("Single flag errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("must be a single sequence flag")));
		TestTrue(TEXT("Flags unchanged"), Sequence->GetFlags() == EMovieSceneSequenceFlags::LoopCuts);

		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([]()
		{
			UMovieSceneSequenceExtensions::GetSequenceFlags(nullptr);
			UMovieSceneSequenceExtensions::SetSequenceFlag(nullptr, EMovieSceneSequenceFlags::Volatile, true);
		});
		TestEqual(TEXT("One error per null call"), Errors.Num(), 2);
		TestTrue(TEXT("Null errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("null sequence")));
	});
}

#endif
