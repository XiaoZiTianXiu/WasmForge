// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "GameFramework/Actor.h"
#include "IAssetTools.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorOutlinerTypes.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "MovieScene.h"
#include "MovieSceneFolder.h"
#include "MovieSceneSequenceID.h"
#include "Sections/MovieSceneSubSection.h"
#include "Templates/SharedPointer.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::LevelSequenceEditor::Tests
{

/**
 * A level sequence opened in Sequencer for the fixture's lifetime, with a possessable carrying a transform track, a root
 * folder, two root folders sharing a name so their path is ambiguous, and a sub-section referencing a child sequence.
 */
struct FOpenNodeGroupSequence
{
	FOpenNodeGroupSequence()
	{
		FolderPath = FString::Printf(TEXT("/Game/Automation/LevelSequenceEditorNodeGroups/%s"), *FGuid::NewGuid().ToString());
		Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
		ChildPackage.Reset(CreatePackage(*(FolderPath + TEXT("/Child"))));
		Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
		Sequence->Initialize();
		Child.Reset(NewObject<ULevelSequence>(ChildPackage.Get(), TEXT("Child"), RF_Public | RF_Standalone | RF_Transactional));
		Child->Initialize();

		UMovieScene* const MovieScene = Sequence->GetMovieScene();
		const FGuid Guid = MovieScene->AddPossessable(TEXT("Grouped"), AActor::StaticClass());
		UMovieScene3DTransformTrack* const Track = MovieScene->AddTrack<UMovieScene3DTransformTrack>(Guid);
		Track->AddSection(*Track->CreateNewSection());
		for (const TCHAR* const FolderName : { TEXT("Folder"), TEXT("Twin"), TEXT("Twin") })
		{
			UMovieSceneFolder* const Folder = NewObject<UMovieSceneFolder>(MovieScene, NAME_None, RF_Transactional);
			Folder->SetFolderName(FolderName);
			MovieScene->AddRootFolder(Folder);
		}

		UMovieSceneSubTrack* const SubTrack = MovieScene->AddTrack<UMovieSceneSubTrack>();
		SubSection = SubTrack->AddSequence(Child.Get(), FFrameNumber(0), MovieScene->GetTickResolution().AsFrameNumber(1.0).Value);
		Package->SetDirtyFlag(false);
		ChildPackage->SetDirtyFlag(false);

		bOpened = ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence.Get());
	}

	~FOpenNodeGroupSequence()
	{
		if (bOpened)
		{
			ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
		}

		Sequence->ClearFlags(RF_Public | RF_Standalone);
		Child->ClearFlags(RF_Public | RF_Standalone);
		Package->SetDirtyFlag(false);
		ChildPackage->SetDirtyFlag(false);
	}

	FString FolderPath;
	TStrongObjectPtr<UPackage> Package;
	TStrongObjectPtr<UPackage> ChildPackage;
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<ULevelSequence> Child;
	UMovieSceneSubSection* SubSection = nullptr;
	bool bOpened = false;
};

/** Denies a content folder in an asset-tools folder filter for the guard's lifetime, as a restricted host does */
struct FScopedNodeGroupFolderDenial
{
	FScopedNodeGroupFolderDenial(TSharedRef<FPathPermissionList> InPermissions, const FString& InFolderPath)
		: Permissions(MoveTemp(InPermissions))
		, Owner(*FGuid::NewGuid().ToString())
	{
		Permissions->AddDenyListItem(Owner, InFolderPath);
	}

	~FScopedNodeGroupFolderDenial()
	{
		Permissions->UnregisterOwner(Owner);
	}

	TSharedRef<FPathPermissionList> Permissions;
	FName Owner;
};

/** The handle of the outliner node labelled InLabel, or a handle with an empty path */
static FLevelSequenceOutlinerNodeHandle FindNodeByLabel(const ULevelSequenceEditorSubsystem& InSubsystem, const TCHAR* const InLabel)
{
	for (const FLevelSequenceOutlinerNodeHandle& Node : InSubsystem.GetOutlinerNodes())
	{
		if (Node.Label == InLabel)
		{
			return Node;
		}
	}
	return FLevelSequenceOutlinerNodeHandle();
}

/** The node paths of InHandles, sorted so comparisons ignore tree order */
static TArray<FString> GetSortedPaths(const TArray<FLevelSequenceOutlinerNodeHandle>& InHandles)
{
	TArray<FString> Paths;
	for (const FLevelSequenceOutlinerNodeHandle& Handle : InHandles)
	{
		Paths.Add(Handle.NodePath);
	}
	Paths.Sort();
	return Paths;
}

} // namespace UE::LevelSequenceEditor::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorNodeGroupTests,
	"AI.Sequencer.LevelSequenceEditorTools.NodeGroups",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorNodeGroupTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	ULevelSequenceEditorSubsystem* const Subsystem = GEditor ? GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	const FOpenNodeGroupSequence Fixture;
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture.bOpened))
	{
		return false;
	}

	const FLevelSequenceOutlinerNodeHandle Binding = FindNodeByLabel(*Subsystem, TEXT("Grouped"));
	const FLevelSequenceOutlinerNodeHandle Folder = FindNodeByLabel(*Subsystem, TEXT("Folder"));
	if (!TestFalse(TEXT("The binding node is listed"), Binding.NodePath.IsEmpty())
		|| !TestFalse(TEXT("The folder node is listed"), Folder.NodePath.IsEmpty()))
	{
		return false;
	}

	TestEqual(TEXT("A new sequence has no groups"), Subsystem->GetNodeGroups().Num(), 0);
	UMovieSceneNodeGroup* const Group = Subsystem->CreateNodeGroup(TEXT("  Lights "), { Binding, Binding });
	if (!TestNotNull(TEXT("CreateNodeGroup returns the group"), Group))
	{
		return false;
	}

	const TArray<UMovieSceneNodeGroup*> Groups = Subsystem->GetNodeGroups();
	TestTrue(TEXT("The group is listed"), Groups.Num() == 1 && Groups[0] == Group);
	TestEqual(TEXT("The group carries its trimmed name"), Subsystem->GetNodeGroupName(Group), FName(TEXT("Lights")));
	TestEqual(TEXT("A node passed twice is a member once"), Group->GetNodes().Num(), 1);
	TestTrue(TEXT("The group lists its member"), GetSortedPaths(Subsystem->GetNodeGroupNodes(Group)) == TArray<FString>{ Binding.NodePath });
	TestFalse(TEXT("A new group does not filter"), Subsystem->IsNodeGroupFilterEnabled(Group));

	Subsystem->AddNodesToNodeGroup(Group, { Folder, Binding });
	TestTrue(TEXT("Added nodes join the group once"), GetSortedPaths(Subsystem->GetNodeGroupNodes(Group)) == GetSortedPaths({ Folder, Binding }));
	TestEqual(TEXT("Two members are stored"), Group->GetNodes().Num(), 2);
	Subsystem->RemoveNodesFromNodeGroup(Group, { Binding, Binding });
	TestTrue(TEXT("Removed nodes leave the group"), GetSortedPaths(Subsystem->GetNodeGroupNodes(Group)) == TArray<FString>{ Folder.NodePath });
	TestEqual(TEXT("One member is stored"), Group->GetNodes().Num(), 1);

	const TArray<FLevelSequenceOutlinerNodeHandle> TrackNodes = Subsystem->GetOutlinerChildren(Binding);
	if (!TestEqual(TEXT("The binding has its transform track"), TrackNodes.Num(), 1))
	{
		return false;
	}

	Subsystem->AddNodesToNodeGroup(Group, { TrackNodes[0] });
	TestTrue(TEXT("The track is a member"), GetSortedPaths(Subsystem->GetNodeGroupNodes(Group)) == GetSortedPaths({ Folder, TrackNodes[0] }));

	// A path left behind by a node that no longer exists, as the group keeps it when a grouped node is deleted
	Group->AddNode(TEXT("NoSuchNode"));
	const TArray<FString> StoredPaths = Subsystem->GetNodeGroupPaths(Group);
	TestEqual(TEXT("Stored paths include the stale path"), StoredPaths.Num(), 3);
	TestTrue(TEXT("The stale path is listed"), StoredPaths.Contains(TEXT("NoSuchNode")));
	TestTrue(TEXT("Handles omit the stale path"), GetSortedPaths(Subsystem->GetNodeGroupNodes(Group)) == GetSortedPaths({ Folder, TrackNodes[0] }));
	Subsystem->RemoveNodePathsFromNodeGroup(Group, { TEXT("NoSuchNode"), TEXT("NeverStored") });
	TArray<FString> RemainingPaths = Subsystem->GetNodeGroupPaths(Group);
	RemainingPaths.Sort();
	TestTrue(TEXT("Stored paths match the handles again"), RemainingPaths == GetSortedPaths({ Folder, TrackNodes[0] }));

	Subsystem->SetNodeGroupName(Group, TEXT(" Lamps "));
	TestEqual(TEXT("The group is renamed to the trimmed name"), Subsystem->GetNodeGroupName(Group), FName(TEXT("Lamps")));
	Subsystem->SetNodeGroupName(Group, TEXT("Lamps"));
	TestEqual(TEXT("Renaming to the current name leaves it"), Subsystem->GetNodeGroupName(Group), FName(TEXT("Lamps")));

	UMovieSceneNodeGroupCollection& NodeGroups = Fixture.Sequence->GetMovieScene()->GetNodeGroups();
	Subsystem->SetNodeGroupFilterEnabled(Group, true);
	TestTrue(TEXT("The group filters"), Subsystem->IsNodeGroupFilterEnabled(Group));
	TestTrue(TEXT("The collection reports an active filter"), NodeGroups.HasAnyActiveFilter());
	Subsystem->SetNodeGroupFilterEnabled(Group, false);
	TestFalse(TEXT("The group no longer filters"), Subsystem->IsNodeGroupFilterEnabled(Group));
	TestFalse(TEXT("The collection reports no active filter"), NodeGroups.HasAnyActiveFilter());

	Subsystem->DeleteNodeGroup(Group);
	TestEqual(TEXT("The deleted group is no longer listed"), Subsystem->GetNodeGroups().Num(), 0);
	TestEqual(TEXT("The collection is empty"), NodeGroups.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorNodeGroupErrorTests,
	"AI.Sequencer.LevelSequenceEditorTools.NodeGroups.ScriptErrors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorNodeGroupErrorTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	ULevelSequenceEditorSubsystem* const Subsystem = GEditor ? GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	// FFrame::KismetExecutionMessage also logs the (empty) script call stack when called from native code.
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, -1);

	// Held past the fixture so the closed-editor checks can pass a group that still exists
	TStrongObjectPtr<UMovieSceneNodeGroup> ClosedGroup;
	{
		const FOpenNodeGroupSequence Fixture;
		if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture.bOpened))
		{
			return false;
		}

		const FLevelSequenceOutlinerNodeHandle Binding = FindNodeByLabel(*Subsystem, TEXT("Grouped"));
		if (!TestFalse(TEXT("The binding node is listed"), Binding.NodePath.IsEmpty()))
		{
			return false;
		}

		UMovieSceneNodeGroup* const Group = Subsystem->CreateNodeGroup(TEXT("Group"), { Binding });
		if (!TestNotNull(TEXT("CreateNodeGroup returns the group"), Group))
		{
			return false;
		}

		ClosedGroup.Reset(Group);

		// A group that belongs to no sequence
		const TStrongObjectPtr<UMovieSceneNodeGroup> Foreign(NewObject<UMovieSceneNodeGroup>(GetTransientPackage()));
		AddExpectedErrorPlain(TEXT("A Sequencer Group is required"), EAutomationExpectedErrorFlags::Contains, 10);
		// Ten calls with the foreign group, then two with the root group while the child sequence is focused
		AddExpectedErrorPlain(TEXT("The group is not a Sequencer Group of the focused sequence"), EAutomationExpectedErrorFlags::Contains, 12);
		for (UMovieSceneNodeGroup* const Rejected : { static_cast<UMovieSceneNodeGroup*>(nullptr), Foreign.Get() })
		{
			TestEqual(TEXT("GetNodeGroupName rejects the group"), Subsystem->GetNodeGroupName(Rejected), FName());
			Subsystem->SetNodeGroupName(Rejected, TEXT("Name"));
			TestTrue(TEXT("GetNodeGroupNodes rejects the group"), Subsystem->GetNodeGroupNodes(Rejected).IsEmpty());
			TestTrue(TEXT("GetNodeGroupPaths rejects the group"), Subsystem->GetNodeGroupPaths(Rejected).IsEmpty());
			Subsystem->AddNodesToNodeGroup(Rejected, { Binding });
			Subsystem->RemoveNodesFromNodeGroup(Rejected, { Binding });
			Subsystem->RemoveNodePathsFromNodeGroup(Rejected, { Binding.NodePath });
			Subsystem->SetNodeGroupFilterEnabled(Rejected, true);
			TestFalse(TEXT("IsNodeGroupFilterEnabled rejects the group"), Subsystem->IsNodeGroupFilterEnabled(Rejected));
			Subsystem->DeleteNodeGroup(Rejected);
		}

		TestFalse(TEXT("The foreign group was not given a filter"), Foreign->GetEnableFilter());

		AddExpectedErrorPlain(TEXT("A Sequencer Group name must not be empty or blank"), EAutomationExpectedErrorFlags::Contains, 4);
		TestNull(TEXT("CreateNodeGroup rejects an empty name"), Subsystem->CreateNodeGroup(NAME_None, {}));
		TestNull(TEXT("CreateNodeGroup rejects a blank name"), Subsystem->CreateNodeGroup(TEXT("  "), {}));
		Subsystem->SetNodeGroupName(Group, NAME_None);
		Subsystem->SetNodeGroupName(Group, TEXT("  "));

		FLevelSequenceOutlinerNodeHandle Missing = Binding;
		Missing.NodePath = TEXT("NoSuchNode");
		AddExpectedErrorPlain(TEXT("Outliner node path 'NoSuchNode' no longer exists"), EAutomationExpectedErrorFlags::Contains, 3);
		TestNull(TEXT("CreateNodeGroup rejects a missing node"), Subsystem->CreateNodeGroup(TEXT("Missing"), { Binding, Missing }));
		Subsystem->AddNodesToNodeGroup(Group, { Missing });
		Subsystem->RemoveNodesFromNodeGroup(Group, { Binding, Missing });

		// A channel row under the transform track, which the Add to Group menu never offers
		const TArray<FLevelSequenceOutlinerNodeHandle> TrackNodes = Subsystem->GetOutlinerChildren(Binding);
		const TArray<FLevelSequenceOutlinerNodeHandle> Rows = TrackNodes.Num() == 1 ? Subsystem->GetOutlinerChildren(TrackNodes[0]) : TArray<FLevelSequenceOutlinerNodeHandle>();
		if (!TestTrue(TEXT("The track has channel rows"), !Rows.IsEmpty()))
		{
			return false;
		}

		AddExpectedErrorPlain(TEXT("does not support this operation"), EAutomationExpectedErrorFlags::Contains, 2);
		TestNull(TEXT("CreateNodeGroup rejects a channel row"), Subsystem->CreateNodeGroup(TEXT("Rows"), { Binding, Rows[0] }));
		Subsystem->AddNodesToNodeGroup(Group, { Rows[0] });
		Subsystem->RemoveNodesFromNodeGroup(Group, { Rows[0] });

		// Two root folders share the path Twin, so no handle can address either
		FLevelSequenceOutlinerNodeHandle Ambiguous = Binding;
		Ambiguous.NodePath = TEXT("Twin");
		AddExpectedErrorPlain(TEXT("Outliner node path 'Twin' is empty or ambiguous"), EAutomationExpectedErrorFlags::Contains, 3);
		TestNull(TEXT("CreateNodeGroup rejects an ambiguous node"), Subsystem->CreateNodeGroup(TEXT("Twins"), { Binding, Ambiguous }));
		Subsystem->AddNodesToNodeGroup(Group, { Ambiguous });
		Subsystem->RemoveNodesFromNodeGroup(Group, { Ambiguous });

		{
			const FScopedNodeGroupFolderDenial Hidden(IAssetTools::Get().GetFolderPermissionList(), Fixture.FolderPath);
			AddExpectedErrorPlain(TEXT("hidden or read-only in this editor"), EAutomationExpectedErrorFlags::Contains, 4);
			TestTrue(TEXT("GetNodeGroups rejects a hidden sequence"), Subsystem->GetNodeGroups().IsEmpty());
			TestEqual(TEXT("GetNodeGroupName rejects a hidden sequence"), Subsystem->GetNodeGroupName(Group), FName());
			TestNull(TEXT("CreateNodeGroup rejects a hidden sequence"), Subsystem->CreateNodeGroup(TEXT("Hidden"), {}));
			Subsystem->SetNodeGroupName(Group, TEXT("Hidden"));
		}

		UMovieScene* const MovieScene = Fixture.Sequence->GetMovieScene();
		MovieScene->SetReadOnly(true);
		AddExpectedErrorPlain(TEXT("The root level sequence is read-only"), EAutomationExpectedErrorFlags::Contains, 6);
		TestNull(TEXT("CreateNodeGroup rejects a read-only sequence"), Subsystem->CreateNodeGroup(TEXT("ReadOnly"), {}));
		Subsystem->SetNodeGroupName(Group, TEXT("ReadOnly"));
		Subsystem->AddNodesToNodeGroup(Group, {});
		Subsystem->RemoveNodesFromNodeGroup(Group, { Binding });
		Subsystem->RemoveNodePathsFromNodeGroup(Group, { Binding.NodePath });
		Subsystem->DeleteNodeGroup(Group);
		Subsystem->SetNodeGroupFilterEnabled(Group, true);
		TestTrue(TEXT("The filter is enabled on a read-only sequence"), Subsystem->IsNodeGroupFilterEnabled(Group));
		Subsystem->SetNodeGroupFilterEnabled(Group, false);
		MovieScene->SetReadOnly(false);

		const TArray<UMovieSceneNodeGroup*> Groups = Subsystem->GetNodeGroups();
		TestTrue(TEXT("Rejected calls leave the one group"), Groups.Num() == 1 && Groups[0] == Group);
		TestEqual(TEXT("Rejected calls leave the group's name"), Subsystem->GetNodeGroupName(Group), FName(TEXT("Group")));
		TestTrue(TEXT("Rejected calls leave the group's member"), GetSortedPaths(Subsystem->GetNodeGroupNodes(Group)) == TArray<FString>{ Binding.NodePath });
		TestEqual(TEXT("Rejected calls store no other member"), Group->GetNodes().Num(), 1);

		// Handles from the session before a close and reopen are refused by every write that takes them
		ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
		if (!TestTrue(TEXT("The fixture sequence reopens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
		{
			return false;
		}

		AddExpectedErrorPlain(TEXT("belongs to a different editor session"), EAutomationExpectedErrorFlags::Contains, 3);
		TestNull(TEXT("CreateNodeGroup rejects a stale handle"), Subsystem->CreateNodeGroup(TEXT("Stale"), { Binding }));
		Subsystem->AddNodesToNodeGroup(Group, { Binding });
		Subsystem->RemoveNodesFromNodeGroup(Group, { Binding });
		TestEqual(TEXT("Stale handles change nothing"), Group->GetNodes().Num(), 1);

		// A root sequence group is not a group of the focused child sequence
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		Sequencer->FocusSequenceInstance(*Fixture.SubSection);
		if (!TestEqual(TEXT("Sequencer focuses the child sequence"), Sequencer->GetFocusedMovieSceneSequence(), static_cast<UMovieSceneSequence*>(Fixture.Child.Get())))
		{
			return false;
		}

		TestTrue(TEXT("The child sequence has no groups"), Subsystem->GetNodeGroups().IsEmpty());
		TestEqual(TEXT("GetNodeGroupName rejects a root group while the child is focused"), Subsystem->GetNodeGroupName(Group), FName());
		Subsystem->SetNodeGroupFilterEnabled(Group, true);
		TestFalse(TEXT("The root group is not filtering"), Group->GetEnableFilter());
	}

	if (!TestFalse(TEXT("No Sequencer is open"), ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer().IsValid()))
	{
		return false;
	}

	AddExpectedErrorPlain(TEXT("No Level Sequence is open in Sequencer"), EAutomationExpectedErrorFlags::Contains, 12);
	TestTrue(TEXT("GetNodeGroups rejects a closed Sequencer"), Subsystem->GetNodeGroups().IsEmpty());
	TestNull(TEXT("CreateNodeGroup rejects a closed Sequencer"), Subsystem->CreateNodeGroup(TEXT("Closed"), {}));
	Subsystem->DeleteNodeGroup(ClosedGroup.Get());
	TestEqual(TEXT("GetNodeGroupName rejects a closed Sequencer"), Subsystem->GetNodeGroupName(ClosedGroup.Get()), FName());
	Subsystem->SetNodeGroupName(ClosedGroup.Get(), TEXT("Closed"));
	TestTrue(TEXT("GetNodeGroupNodes rejects a closed Sequencer"), Subsystem->GetNodeGroupNodes(ClosedGroup.Get()).IsEmpty());
	TestTrue(TEXT("GetNodeGroupPaths rejects a closed Sequencer"), Subsystem->GetNodeGroupPaths(ClosedGroup.Get()).IsEmpty());
	Subsystem->AddNodesToNodeGroup(ClosedGroup.Get(), {});
	Subsystem->RemoveNodesFromNodeGroup(ClosedGroup.Get(), {});
	Subsystem->RemoveNodePathsFromNodeGroup(ClosedGroup.Get(), {});
	Subsystem->SetNodeGroupFilterEnabled(ClosedGroup.Get(), true);
	TestFalse(TEXT("IsNodeGroupFilterEnabled rejects a closed Sequencer"), Subsystem->IsNodeGroupFilterEnabled(ClosedGroup.Get()));

	return true;
}

#endif
