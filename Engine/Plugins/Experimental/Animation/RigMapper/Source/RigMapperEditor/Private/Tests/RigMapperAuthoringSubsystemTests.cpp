// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperAuthoringSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimCurveMetadata.h"
#include "Animation/AnimInstance.h"
#include "Animation/MirrorDataTable.h"
#include "Animation/Skeleton.h"
#include "CrossRig/RigMapperAuthoringSetupResolver.h"
#include "CrossRig/RigMapperPoseAuthoringViewModel.h"
#include "CrossRig/RigMapperPoseMappingService.h"
#include "CrossRig/RigMapperSemanticMatcher.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "RigMapperDefinition.h"
#include "RigMapperProcessor.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"

#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSubsystemSessionTest,
	"RigMapper.CrossRig.Authoring.Subsystem.Sessions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSubsystemSessionTest::RunTest(const FString& Parameters)
{
	URigMapperAuthoringSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Authoring subsystem exists in the editor"), Subsystem))
	{
		return false;
	}
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	URigMapperDefinition* Other = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	ON_SCOPE_EXIT
	{
		Subsystem->CloseSession(Definition, true);
		Subsystem->CloseSession(Other, true);
	};

	const FRigMapperScriptSessionInfo Opened = Subsystem->OpenSession(Definition);
	TestTrue(TEXT("OpenSession explicitly opens a session successfully"), Opened.bExists && Opened.bSucceeded);
	const TSharedPtr<FRigMapperPoseAuthoringViewModel> First = Subsystem->GetOrCreateSession(Definition);
	TestTrue(TEXT("A session is created on first use"), First.IsValid());
	TestTrue(TEXT("The same definition gets the same session (shared by the tab and scripts)"),
		Subsystem->GetOrCreateSession(Definition) == First);
	TestTrue(TEXT("Another definition gets its own session"), Subsystem->GetOrCreateSession(Other) != First);
	TestNotNull(TEXT("A session without the editor creates the definition's editor graph"),
		Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph.Get()));

	const FRigMapperScriptSessionInfo Info = Subsystem->GetSession(Definition);
	TestTrue(TEXT("Session info names its definition"), Info.Definition == Definition);
	TestTrue(TEXT("An open session read succeeds and reports existence"), Info.bExists && Info.bSucceeded);
	TestEqual(TEXT("Opening an existing session is idempotent"), Subsystem->OpenSession(Definition).Revision, Info.Revision);
	TestFalse(TEXT("A new session has no rigs"), Info.bConfigured);
	TestEqual(TEXT("A new session starts at readiness step 1"), Info.ReadinessStep, 1);

	bool bListed = false;
	for (const FRigMapperScriptSessionInfo& Listed : Subsystem->ListSessions())
	{
		bListed |= Listed.Definition == Definition;
	}
	TestTrue(TEXT("ListSessions includes the open session"), bListed);

	// Stale edits are rejected without changing anything; a matching revision is accepted and advances it.
	const FRigMapperScriptSessionInfo Stale = Subsystem->StartNewMappingGroup(Definition, Info.Revision + 5);
	TestTrue(TEXT("A stale ExpectedRevision is rejected"), Stale.Status.Contains(TEXT("changed since revision")));
	TestTrue(TEXT("A stale SetRule revision is rejected"),
		Subsystem->SetRule(Definition, ERigMapperScriptRule::Independent, Info.Revision + 5).Status.Contains(TEXT("changed since revision")));
	TestFalse(TEXT("A stale edit never reports success"), Stale.bSucceeded);
	TestTrue(TEXT("A stale failure still describes the existing session"), Stale.bExists);
	TestEqual(TEXT("A rejected edit leaves the revision unchanged"), Subsystem->GetSession(Definition).Revision, Info.Revision);
	const FRigMapperScriptSessionInfo Invalid = Subsystem->StartNewMappingGroup(Definition, -2);
	TestTrue(TEXT("Only -1 skips the revision check"), !Invalid.bSucceeded && Invalid.Status.Contains(TEXT("is invalid")));
	TestEqual(TEXT("An invalid revision leaves the revision unchanged"), Subsystem->GetSession(Definition).Revision, Info.Revision);
	const FRigMapperScriptSessionInfo Accepted = Subsystem->StartNewMappingGroup(Definition, Info.Revision);
	TestTrue(TEXT("A matching ExpectedRevision is accepted and advances the revision"), Accepted.Revision > Info.Revision);
	TestTrue(TEXT("Accepted edits report success"), Accepted.bSucceeded);

	// Calls that need rigs explain what to do instead of failing silently.
	TArray<FRigMapperScriptChannelValue> Values;
	FRigMapperScriptChannelValue& Jaw = Values.AddDefaulted_GetRef();
	Jaw.Name = TEXT("jaw");
	Jaw.Value = 0.5;
	TestTrue(TEXT("Posing without rigs asks for ConfigureRigs"),
		Subsystem->SetChannelValues(Definition, true, Values).Status.Contains(TEXT("Configure both rigs")));
	TestTrue(TEXT("Choosing channels without rigs asks for ConfigureRigs"),
		Subsystem->SetChannelsIncluded(Definition, true, { TEXT("jaw") }, true).Status.Contains(TEXT("ConfigureRigs")));
	TestEqual(TEXT("Listing channels without rigs returns nothing"), Subsystem->ListChannels(Definition, true).Num(), 0);
	TestFalse(TEXT("Reviewing without rigs reports failure"), Subsystem->ReviewProposal(Definition).bSucceeded);
	TestFalse(TEXT("Subsystem reports an ineligible manual rule as failed"),
		Subsystem->SetRule(Definition, ERigMapperScriptRule::CombinedExpression).bSucceeded);
	TestFalse(TEXT("Choosing channels without rigs reports failure"),
		Subsystem->SetChannelsIncluded(Definition, true, { TEXT("jaw") }, true).bSucceeded);
	TestFalse(TEXT("Resetting without rigs reports failure"), Subsystem->ResetPose(Definition, true).bSucceeded);
	TestFalse(TEXT("New Example without rigs reports failure"), Subsystem->StartNewExample(Definition).bSucceeded);
	TestFalse(TEXT("Recall without an example reports failure"), Subsystem->RecallExample(Definition, TEXT("Missing")).bSucceeded);
	TestFalse(TEXT("Posing without rigs reports failure"), Subsystem->SetChannelValues(Definition, true, Values).bSucceeded);

	// Rig Setup drafts are shared with the tab and never dirty the session; preflight explains what is missing.
	{
		const bool bDirtyBeforeDraft = Subsystem->GetSession(Definition).bDirty;
		const int64 RevisionBeforeDraft = Subsystem->GetSession(Definition).Revision;
		// The draft meshes do not exist on purpose; reading their defaults logs each missing mesh.
		AddExpectedMessagePlain(TEXT("Failed to find object 'Object /Game/Missing/"), ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, 0);
		FRigMapperScriptRigSettings Draft;
		Draft.Mesh = FSoftObjectPath(TEXT("/Game/Missing/SK_Nope.SK_Nope"));
		Draft.Provider = ERigMapperScriptProvider::RawCurves;
		const FRigMapperScriptSessionInfo Drafted = Subsystem->SetRigDraft(Definition, true, Draft);
		TestTrue(TEXT("SetRigDraft succeeds without configuring"), Drafted.bSucceeded);
		TestFalse(TEXT("A draft does not configure the rigs"), Drafted.bConfigured);
		TestEqual(TEXT("A draft does not dirty the session"), Drafted.bDirty, bDirtyBeforeDraft);
		TestTrue(TEXT("A draft advances the revision so the tab adopts it"), Drafted.Revision > RevisionBeforeDraft);
		TestEqual(TEXT("The source draft holds the mesh"), Drafted.DraftSource.Mesh.ToString(), Draft.Mesh.ToString());
		TestTrue(TEXT("The target draft is still empty"), Drafted.DraftTarget.Mesh.IsNull());
		TestFalse(TEXT("An incomplete draft pair reports a setup error"), Drafted.DraftSetupError.IsEmpty());
		TestTrue(TEXT("The view model exposes the same draft"),
			First->GetDraft(true).Mesh.ToString() == Draft.Mesh.ToString());

		FRigMapperScriptRigSettings ProviderOnly;
		ProviderOnly.Provider = ERigMapperScriptProvider::ControlCurves;
		const FRigMapperScriptSessionInfo ProviderSet = Subsystem->SetRigDraft(Definition, false, ProviderOnly, true);
		TestEqual(TEXT("An explicit provider is applied"), ProviderSet.DraftTarget.Provider, ERigMapperScriptProvider::ControlCurves);
		FRigMapperScriptRigSettings MeshOnly;
		MeshOnly.Mesh = FSoftObjectPath(TEXT("/Game/Missing/SK_Other.SK_Other"));
		const FRigMapperScriptSessionInfo MeshSet = Subsystem->SetRigDraft(Definition, false, MeshOnly);
		TestEqual(TEXT("A mesh-only draft keeps the provider"), MeshSet.DraftTarget.Provider, ERigMapperScriptProvider::ControlCurves);
		TestEqual(TEXT("A mesh-only draft sets the mesh"), MeshSet.DraftTarget.Mesh.ToString(), MeshOnly.Mesh.ToString());
		const FRigMapperScriptSessionInfo FromDrafts = Subsystem->ConfigureRigsFromDrafts(Definition);
		TestFalse(TEXT("Start Posing with an unusable draft fails"), FromDrafts.bSucceeded);
		TestFalse(TEXT("A failed Start Posing does not configure"), FromDrafts.bConfigured);
		TestEqual(TEXT("Matching before configure returns nothing"),
			Subsystem->SuggestChannelMatches(Definition, { TEXT("jaw_open") }).Num(), 0);
	}

	TestTrue(TEXT("Starting a group dirties authoring state"), Subsystem->GetSession(Definition).bDirty);
	const FRigMapperScriptSessionInfo BeforeDiscard = Subsystem->GetSession(Definition);
	const FRigMapperScriptSessionInfo RebuildBlocked = Subsystem->ConfigureRigs(Definition,
		FRigMapperScriptRigSettings(), FRigMapperScriptRigSettings());
	const FRigMapperScriptSessionInfo GroupBlocked = Subsystem->StartNewMappingGroup(Definition);
	const FRigMapperScriptSessionInfo LoadBlocked = Subsystem->LoadSession(Definition, TEXT(""));
	TestTrue(TEXT("Reconfigure requires consent before discarding dirty state"),
		!RebuildBlocked.bSucceeded && RebuildBlocked.Status.Contains(TEXT("bDiscardExisting")));
	TestTrue(TEXT("New group requires consent before discarding dirty state"),
		!GroupBlocked.bSucceeded && GroupBlocked.Status.Contains(TEXT("bDiscardExisting")));
	TestTrue(TEXT("Load requires consent before discarding dirty state"),
		!LoadBlocked.bSucceeded && LoadBlocked.Status.Contains(TEXT("bDiscardExisting")));
	TestFalse(TEXT("Closing dirty state requires explicit discard consent"), Subsystem->CloseSession(Definition));
	TestEqual(TEXT("Discard rejections leave the revision unchanged"),
		Subsystem->GetSession(Definition).Revision, BeforeDiscard.Revision);
	TestEqual(TEXT("Discard rejections leave session status unchanged"),
		Subsystem->GetSession(Definition).Status, BeforeDiscard.Status);
	TestTrue(TEXT("Consenting to a new group succeeds"),
		Subsystem->StartNewMappingGroup(Definition, BeforeDiscard.Revision, true).bSucceeded);
	const FRigMapperScriptSessionInfo ConfigureFailed = Subsystem->ConfigureRigs(Definition,
		FRigMapperScriptRigSettings(), FRigMapperScriptRigSettings(), -1, true);
	TestTrue(TEXT("Consented invalid configure reports initialization failure, not discard refusal"),
		!ConfigureFailed.bSucceeded && !ConfigureFailed.Status.Contains(TEXT("bDiscardExisting")));
	const FRigMapperScriptSessionInfo LoadFailed = Subsystem->LoadSession(Definition, TEXT(""), -1, true);
	TestTrue(TEXT("Consented invalid load reports file failure, not discard refusal"),
		!LoadFailed.bSucceeded && !LoadFailed.Status.Contains(TEXT("bDiscardExisting")));

	const int64 RevisionBeforeClose = Subsystem->GetSession(Definition).Revision;
	TestTrue(TEXT("A session no editor shows can be explicitly discarded and closed"), Subsystem->CloseSession(Definition, true));
	TestFalse(TEXT("Reading after close does not reopen the session"), Subsystem->GetSession(Definition).bExists);
	const FRigMapperScriptSessionInfo ReopenedInfo = Subsystem->OpenSession(Definition);
	TestTrue(TEXT("A closed session is replaced only by explicit open"), ReopenedInfo.bSucceeded);
	// Otherwise a revision read from the closed session could be accepted by the new one once it reached that count.
	TestTrue(TEXT("A reopened session's revisions do not reach the closed session's"), ReopenedInfo.Revision > RevisionBeforeClose);
	TestEqual(TEXT("A revision from the closed session is rejected"),
		Subsystem->StartNewMappingGroup(Definition, RevisionBeforeClose).bSucceeded, false);
	const TSharedPtr<FRigMapperPoseAuthoringViewModel> Reopened = Subsystem->GetOrCreateSession(Definition);
	TestTrue(TEXT("Explicit reopen creates a fresh session"), Reopened != First);
	// Synthetic persisted evidence isolates the example-loss guard without loading real meshes or
	// exposing private proposal state. The underlying session object is mutable, so the fixture may seed it.
	FRigMapperPoseAuthoringSession& Fixture = const_cast<FRigMapperPoseAuthoringSession&>(Reopened->GetSession());
	Fixture.Examples.AddDefaulted_GetRef().Label = TEXT("Saved example");
	TestFalse(TEXT("Synthetic saved evidence remains clean"), Reopened->IsDirty());
	const int64 BeforeRecallFailure = Subsystem->GetSession(Definition).Revision;
	TestTrue(TEXT("Example lookup is case-sensitive"),
		Subsystem->RecallExample(Definition, TEXT("saved example")).Status.Contains(TEXT("No example has the exact name")));
	TestTrue(TEXT("A stale New Example revision is rejected"),
		Subsystem->StartNewExample(Definition, BeforeRecallFailure + 1).Status.Contains(TEXT("changed since revision")));
	TestTrue(TEXT("A stale Recall revision is rejected"),
		Subsystem->RecallExample(Definition, TEXT("Saved example"), BeforeRecallFailure + 1).Status.Contains(TEXT("changed since revision")));
	TestTrue(TEXT("A stale Update Example revision is rejected"),
		Subsystem->UpdateExample(Definition, TEXT("Saved example"), BeforeRecallFailure + 1).Status.Contains(TEXT("changed since revision")));
	TestTrue(TEXT("A stale Rename Example revision is rejected"),
		Subsystem->RenameExample(Definition, TEXT("Saved example"), TEXT("Stale"), BeforeRecallFailure + 1)
			.Status.Contains(TEXT("changed since revision")));
	TestTrue(TEXT("Update Example looks up an exact case-sensitive label"),
		!Subsystem->UpdateExample(Definition, TEXT("saved example")).bSucceeded);
	TestTrue(TEXT("Rename Example looks up an exact case-sensitive label"),
		!Subsystem->RenameExample(Definition, TEXT("saved example"), TEXT("Renamed")).bSucceeded);
	TestEqual(TEXT("Rejected example operations preserve revision"), Subsystem->GetSession(Definition).Revision, BeforeRecallFailure);
	FRigMapperAuthoringExampleReplay& SavedReplay = Fixture.ExampleReplays.AddDefaulted_GetRef();
	SavedReplay.Label = TEXT("Saved example");
	Fixture.Examples.AddDefaulted_GetRef().Label = TEXT("Taken label");
	TestFalse(TEXT("Rename rejects an exact duplicate label"),
		Subsystem->RenameExample(Definition, TEXT("Saved example"), TEXT("Taken label"), BeforeRecallFailure).bSucceeded);
	TestFalse(TEXT("Rename rejects an empty label"),
		Subsystem->RenameExample(Definition, TEXT("Saved example"), TEXT("  "), BeforeRecallFailure).bSucceeded);
	const FRigMapperScriptSessionInfo Renamed = Subsystem->RenameExample(Definition, TEXT("Saved example"), TEXT("Renamed example"), BeforeRecallFailure);
	TestTrue(TEXT("Rename Example updates a persisted example by exact name"), Renamed.bSucceeded);
	TestEqual(TEXT("Rename updates fitting evidence label"), Fixture.Examples[0].Label, FString(TEXT("Renamed example")));
	TestEqual(TEXT("Rename updates paired replay label"), Fixture.ExampleReplays[0].Label, FString(TEXT("Renamed example")));
	TestTrue(TEXT("A current Rename Example revision succeeds"),
		Subsystem->RenameExample(Definition, TEXT("Renamed example"), TEXT("Saved example"), Renamed.Revision).bSucceeded);
	TestFalse(TEXT("New group requires consent even for clean saved examples"),
		Subsystem->StartNewMappingGroup(Definition).bSucceeded);
	TestFalse(TEXT("Reconfigure requires consent even for clean saved examples"),
		Subsystem->ConfigureRigs(Definition, FRigMapperScriptRigSettings(), FRigMapperScriptRigSettings()).bSucceeded);
	TestEqual(TEXT("Rejected replacement preserves both saved examples"), Subsystem->GetSession(Definition).ExampleLabels.Num(), 2);
	TestTrue(TEXT("Renaming persisted examples marks the session dirty and closes with explicit consent"), Subsystem->CloseSession(Definition, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSubsystemClearDraftCoreTest,
	"RigMapper.CrossRig.Authoring.Subsystem.ClearRigDraftFields.Core",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSubsystemClearDraftCoreTest::RunTest(const FString& Parameters)
{
	URigMapperAuthoringSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Authoring subsystem exists"), Subsystem))
	{
		return false;
	}
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	ON_SCOPE_EXIT
	{
		Subsystem->CloseSession(Definition, true);
	};
	const FRigMapperScriptSessionInfo Opened = Subsystem->OpenSession(Definition);
	TestTrue(TEXT("The content-independent session opens"), Opened.bSucceeded);
	// The draft mesh does not exist on purpose; reading its defaults logs the missing mesh.
	AddExpectedMessagePlain(TEXT("Failed to find object 'Object /Game/Drafts/CoreMesh"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 0);
	FRigMapperScriptRigSettings Draft;
	Draft.Mesh = FSoftObjectPath(TEXT("/Game/Drafts/CoreMesh.CoreMesh"));
	Draft.ControlRig = FSoftObjectPath(TEXT("/Game/Drafts/CoreRig.CoreRig"));
	Draft.PostProcessAnimBlueprint = FSoftObjectPath(TEXT("/Game/Drafts/CorePost.CorePost_C"));
	Draft.PoseAsset = FSoftObjectPath(TEXT("/Game/Drafts/CorePose.CorePose"));
	Draft.Animation = FSoftObjectPath(TEXT("/Game/Drafts/CoreAnimation.CoreAnimation"));
	Draft.TimeSeconds = 4.0;
	Draft.Provider = ERigMapperScriptProvider::ControlCurves;
	TestTrue(TEXT("Seed the source draft without loading assets"), Subsystem->SetRigDraft(Definition, true, Draft, true).bSucceeded);
	TestTrue(TEXT("Seed the target draft without loading assets"), Subsystem->SetRigDraft(Definition, false, Draft, true).bSucceeded);
	const FRigMapperScriptSessionInfo Before = Subsystem->GetSession(Definition);
	TestFalse(TEXT("An empty selection is rejected"), Subsystem->ClearRigDraftFields(Definition, true, {}).bSucceeded);
	TestFalse(TEXT("Duplicate fields are rejected"), Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::ControlRig, ERigMapperScriptRigDraftField::ControlRig }).bSucceeded);
	TestFalse(TEXT("Mixed valid and unknown fields are rejected atomically"), Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::ControlRig, static_cast<ERigMapperScriptRigDraftField>(255) }).bSucceeded);
	TestTrue(TEXT("The opened revision is now stale"), Opened.Revision < Before.Revision);
	TestFalse(TEXT("Older revisions are rejected"), Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::ControlRig }, Opened.Revision).bSucceeded);
	TestFalse(TEXT("Future revisions are rejected"), Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::ControlRig }, Before.Revision + 1).bSucceeded);
	const FRigMapperScriptSessionInfo Rejected = Subsystem->GetSession(Definition);
	TestEqual(TEXT("Rejected calls preserve the revision"), Rejected.Revision, Before.Revision);
	TestEqual(TEXT("Rejected calls preserve a populated field"), Rejected.DraftSource.ControlRig, Draft.ControlRig);
	const FRigMapperScriptSessionInfo Cleared = Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::ControlRig, ERigMapperScriptRigDraftField::PostProcessAnimBlueprint,
			ERigMapperScriptRigDraftField::PoseAsset, ERigMapperScriptRigDraftField::Animation }, Before.Revision);
	TestTrue(TEXT("Selective clearing succeeds"), Cleared.bSucceeded);
	TestTrue(TEXT("Every selected asset field is cleared"), Cleared.DraftSource.ControlRig.IsNull()
		&& Cleared.DraftSource.PostProcessAnimBlueprint.IsNull() && Cleared.DraftSource.PoseAsset.IsNull()
		&& Cleared.DraftSource.Animation.IsNull());
	TestEqual(TEXT("Clearing animation resets sample time"), Cleared.DraftSource.TimeSeconds, 0.0);
	TestEqual(TEXT("Unselected mesh is preserved"), Cleared.DraftSource.Mesh, Draft.Mesh);
	TestEqual(TEXT("The other draft is preserved"), Cleared.DraftTarget.ControlRig, Draft.ControlRig);
	Draft.Provider = ERigMapperScriptProvider::RawCurves;
	TestTrue(TEXT("Refill before clearing the mesh"), Subsystem->SetRigDraft(Definition, true, Draft, true).bSucceeded);
	const FRigMapperScriptSessionInfo MeshCleared = Subsystem->ClearRigDraftFields(Definition, true, { ERigMapperScriptRigDraftField::Mesh });
	TestTrue(TEXT("Clearing the mesh drops incompatible mesh-bound picks"), MeshCleared.bSucceeded && MeshCleared.DraftSource.Mesh.IsNull()
		&& MeshCleared.DraftSource.ControlRig.IsNull() && MeshCleared.DraftSource.PostProcessAnimBlueprint.IsNull()
		&& MeshCleared.DraftSource.PoseAsset.IsNull());
	TestEqual(TEXT("Mesh clearing preserves animation"), MeshCleared.DraftSource.Animation, Draft.Animation);
	const FRigMapperScriptSessionInfo Repeated = Subsystem->ClearRigDraftFields(Definition, true, { ERigMapperScriptRigDraftField::Mesh });
	TestTrue(TEXT("Repeated mesh clearing succeeds"), Repeated.bSucceeded);
	TestEqual(TEXT("Repeated clearing preserves animation"), Repeated.DraftSource.Animation, Draft.Animation);
	TestEqual(TEXT("Repeated clearing preserves sample time"), Repeated.DraftSource.TimeSeconds, Draft.TimeSeconds);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSubsystemClearDraftTest,
	"RigMapper.CrossRig.Authoring.Subsystem.ClearRigDraftFields.Configured",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSubsystemClearDraftTest::RunTest(const FString& Parameters)
{
	UEditorEngine* const Editor = GEditor;
	if (Editor == nullptr)
	{
		AddError(TEXT("The live-driver test requires an editor instance."));
		return false;
	}
	URigMapperAuthoringSubsystem* Subsystem = Editor->GetEditorSubsystem<URigMapperAuthoringSubsystem>();
	if (!TestNotNull(TEXT("Authoring subsystem exists in the editor"), Subsystem))
	{
		return false;
	}
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	ON_SCOPE_EXIT
	{
		Subsystem->CloseSession(Definition, true);
	};
	TestTrue(TEXT("Open the authoring session"), Subsystem->OpenSession(Definition).bSucceeded);

	const TSharedPtr<FRigMapperPoseAuthoringViewModel> Session = Subsystem->GetOrCreateSession(Definition);
	USkeletalMesh* NativeMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestTrue(TEXT("The native SkeletalCube is available for live-driver coverage"), NativeMesh != nullptr))
	{
		return false;
	}
	USkeleton* NativeSkeleton = NativeMesh->GetSkeleton();
	if (!TestNotNull(TEXT("SkeletalCube has a skeleton for raw-curve metadata"), NativeSkeleton))
	{
		return false;
	}
	for (TObjectIterator<UMirrorDataTable> It; It; ++It)
	{
		if (It->Skeleton == NativeSkeleton)
		{
			AddWarning(FString::Printf(TEXT("SKIPPED live-driver coverage: mirror data table %s uses the engine test skeleton."),
				*It->GetPathName()));
			return true;
		}
	}
	if (Editor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED live-driver coverage: an idle editor is required."));
		return true;
	}
	// Keep temporary metadata edits and the driver's pose work out of the interactive editor's undo history.
	const TStrongObjectPtr<UTransactor> Previous(Editor->Trans);
	const TStrongObjectPtr<UTransBuffer> Buffer(NewObject<UTransBuffer>());
	Buffer->Initialize(4 * 1024 * 1024);
	Editor->Trans = Buffer.Get();
	const bool bWasDirty = NativeSkeleton->GetPackage()->IsDirty();
	const bool bHadMetaData = NativeSkeleton->GetAssetUserData<UAnimCurveMetaData>() != nullptr;
	const FName NativeCurveName(*FString::Printf(TEXT("RigMapperClearDraftRegression_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	const bool bAddedCurve = NativeSkeleton->AddCurveMetaData(NativeCurveName, false);
	ON_SCOPE_EXIT
	{
		Subsystem->CloseSession(Definition, true);
		if (bAddedCurve)
		{
			NativeSkeleton->RemoveCurveMetaData(NativeCurveName);
		}
		if (!bHadMetaData)
		{
			NativeSkeleton->RemoveUserDataOfClass(UAnimCurveMetaData::StaticClass());
		}
		NativeSkeleton->GetPackage()->SetDirtyFlag(bWasDirty);
		Editor->Trans = Previous.Get();
		Buffer->Reset(NSLOCTEXT("RigMapperAuthoringSubsystemTests", "DiscardClearDraftUndo", "Discard test undo history"));
	};
	if (!TestTrue(TEXT("Add a temporary curve so Raw Curves creates a real driver channel"), bAddedCurve))
	{
		return false;
	}

	FRigMapperScriptRigSettings NativeSource;
	NativeSource.Mesh = FSoftObjectPath(NativeMesh);
	NativeSource.Provider = ERigMapperScriptProvider::RawCurves;
	const FRigMapperScriptRigSettings NativeTarget = NativeSource;
	const FRigMapperScriptSessionInfo Configured = Subsystem->ConfigureRigs(Definition, NativeSource, NativeTarget);
	if (!TestTrue(TEXT("ConfigureRigs initializes both native Raw Curves drivers"), Configured.bSucceeded && Configured.bConfigured))
	{
		return false;
	}
	TestTrue(TEXT("The view model reports both live drivers configured"), Session->IsConfigured());
	FRigMapperPoseAuthoringSession& SessionState = const_cast<FRigMapperPoseAuthoringSession&>(Session->GetSession());
	const FString NativeCurveNameString = NativeCurveName.ToString();
	TestNotNull(TEXT("The source driver exposes the temporary raw curve"), Session->FindChannel(true, NativeCurveNameString));
	TestNotNull(TEXT("The target driver exposes the temporary raw curve"), Session->FindChannel(false, NativeCurveNameString));

	FRigMapperScriptChannelValue SourceValue;
	SourceValue.Name = NativeCurveNameString;
	SourceValue.Value = 0.25;
	FRigMapperScriptChannelValue TargetValue;
	TargetValue.Name = NativeCurveNameString;
	TargetValue.Value = 0.75;
	TestTrue(TEXT("Pose the configured source driver"), Subsystem->SetChannelValues(Definition, true, { SourceValue }).bSucceeded);
	TestTrue(TEXT("Pose the configured target driver"), Subsystem->SetChannelValues(Definition, false, { TargetValue }).bSucceeded);
	TestTrue(TEXT("Include the source channel in recorded evidence"),
		Subsystem->SetChannelsIncluded(Definition, true, { NativeCurveNameString }, true).bSucceeded);
	TestTrue(TEXT("Include the target channel in recorded evidence"),
		Subsystem->SetChannelsIncluded(Definition, false, { NativeCurveNameString }, true).bSucceeded);
	if (!TestTrue(TEXT("Record a real source/target example before clearing a draft mesh"),
		Subsystem->AddExample(Definition, TEXT("Existing example")).bSucceeded)
		|| !TestTrue(TEXT("The live setup has one saved example"), SessionState.Examples.Num() == 1))
	{
		return false;
	}

	// The draft meshes do not exist on purpose; reading their defaults logs each missing mesh.
	AddExpectedMessagePlain(TEXT("Failed to find object 'Object /Game/Drafts/"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 0);
	FRigMapperScriptRigSettings SourceDraft;
	SourceDraft.Mesh = FSoftObjectPath(TEXT("/Game/Drafts/Source.Source"));
	SourceDraft.Provider = ERigMapperScriptProvider::ControlCurves;
	SourceDraft.ControlRig = FSoftObjectPath(TEXT("/Game/Drafts/SourceRig.SourceRig"));
	SourceDraft.PostProcessAnimBlueprint = FSoftObjectPath(TEXT("/Game/Drafts/SourcePost.SourcePost_C"));
	SourceDraft.PoseAsset = FSoftObjectPath(TEXT("/Game/Drafts/SourcePose.SourcePose"));
	SourceDraft.Animation = FSoftObjectPath(TEXT("/Game/Drafts/SourceAnimation.SourceAnimation"));
	SourceDraft.TimeSeconds = 4.5;
	FRigMapperScriptRigSettings TargetDraft;
	TargetDraft.Mesh = FSoftObjectPath(TEXT("/Game/Drafts/Target.Target"));
	TargetDraft.Provider = ERigMapperScriptProvider::RawCurves;
	TestTrue(TEXT("Set the source draft"), Subsystem->SetRigDraft(Definition, true, SourceDraft, true).bSucceeded);
	TestTrue(TEXT("Set the target draft"), Subsystem->SetRigDraft(Definition, false, TargetDraft, true).bSucceeded);
	const FRigMapperScriptSessionInfo BeforeSingleClear = Subsystem->GetSession(Definition);
	const FRigMapperScriptSessionInfo SingleCleared = Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::PoseAsset }, BeforeSingleClear.Revision);
	TestTrue(TEXT("A single field can be cleared"), SingleCleared.bSucceeded && SingleCleared.DraftSource.PoseAsset.IsNull());
	TestEqual(TEXT("Clearing PoseAsset preserves the post-process override"),
		SingleCleared.DraftSource.PostProcessAnimBlueprint, SourceDraft.PostProcessAnimBlueprint);
	TestEqual(TEXT("Clearing PoseAsset preserves the explicit Control Rig"), SingleCleared.DraftSource.ControlRig, SourceDraft.ControlRig);
	TestEqual(TEXT("Clearing PoseAsset preserves the animation"), SingleCleared.DraftSource.Animation, SourceDraft.Animation);
	const FRigMapperScriptSessionInfo BeforeClear = Subsystem->GetSession(Definition);

	const TArray<ERigMapperScriptRigDraftField> NonMeshFields =
	{
		ERigMapperScriptRigDraftField::ControlRig,
		ERigMapperScriptRigDraftField::PostProcessAnimBlueprint,
		ERigMapperScriptRigDraftField::PoseAsset,
		ERigMapperScriptRigDraftField::Animation
	};
	const FRigMapperScriptSessionInfo Cleared = Subsystem->ClearRigDraftFields(Definition, true, NonMeshFields, BeforeClear.Revision);
	TestTrue(TEXT("Clear selected draft fields succeeds with the current revision"), Cleared.bSucceeded);
	TestTrue(TEXT("Clear advances the session revision"), Cleared.Revision > BeforeClear.Revision);
	TestEqual(TEXT("ControlRig is cleared"), Cleared.DraftSource.ControlRig.ToString(), FString());
	TestEqual(TEXT("Post-process AnimBlueprint is cleared"), Cleared.DraftSource.PostProcessAnimBlueprint.ToString(), FString());
	TestEqual(TEXT("PoseAsset is cleared"), Cleared.DraftSource.PoseAsset.ToString(), FString());
	TestEqual(TEXT("Animation is cleared"), Cleared.DraftSource.Animation.ToString(), FString());
	TestEqual(TEXT("Clearing Animation resets its sample time"), Cleared.DraftSource.TimeSeconds, 0.0);
	TestEqual(TEXT("Unselected mesh is preserved"), Cleared.DraftSource.Mesh.ToString(), SourceDraft.Mesh.ToString());
	TestEqual(TEXT("Unselected provider is preserved"), Cleared.DraftSource.Provider, SourceDraft.Provider);
	TestEqual(TEXT("The other rig's draft is preserved"), Cleared.DraftTarget.Mesh.ToString(), TargetDraft.Mesh.ToString());
	TestEqual(TEXT("Draft clearing leaves current source rig settings unchanged"), Cleared.Source.Mesh, NativeSource.Mesh);
	TestEqual(TEXT("Draft clearing leaves current target rig settings unchanged"), Cleared.Target.Mesh, NativeTarget.Mesh);
	TestTrue(TEXT("Draft clearing preserves recorded examples"), Cleared.ExampleLabels == TArray<FString>({ TEXT("Existing example") }));

	FRigMapperScriptRigSettings ValidationDraft;
	ValidationDraft.ControlRig = FSoftObjectPath(TEXT("/Game/Drafts/ValidationRig.ValidationRig"));
	TestTrue(TEXT("Seed a non-empty field for atomic validation checks"), Subsystem->SetRigDraft(Definition, true, ValidationDraft).bSucceeded);
	const FRigMapperScriptSessionInfo BeforeInvalid = Subsystem->GetSession(Definition);
	TestFalse(TEXT("An empty field list is rejected"), Subsystem->ClearRigDraftFields(Definition, true, {}).bSucceeded);
	TestFalse(TEXT("Duplicate fields are rejected"), Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::PoseAsset, ERigMapperScriptRigDraftField::PoseAsset }).bSucceeded);
	TestFalse(TEXT("Unknown enum values are rejected before any field is cleared"), Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::ControlRig, static_cast<ERigMapperScriptRigDraftField>(255) }).bSucceeded);
	TestTrue(TEXT("A future ExpectedRevision is rejected"), Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::Mesh }, BeforeInvalid.Revision + 1).Status.Contains(TEXT("changed since revision")));
	TestTrue(TEXT("The earlier clear revision is older than the current revision"), BeforeClear.Revision < BeforeInvalid.Revision);
	TestTrue(TEXT("An actually stale older clear revision is rejected"), Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::Mesh }, BeforeClear.Revision).Status.Contains(TEXT("changed since revision")));
	const FRigMapperScriptSessionInfo AfterInvalid = Subsystem->GetSession(Definition);
	TestEqual(TEXT("Rejected clear requests do not advance the revision"), AfterInvalid.Revision, BeforeInvalid.Revision);
	TestEqual(TEXT("Rejected clear requests preserve the mesh"), AfterInvalid.DraftSource.Mesh.ToString(), BeforeInvalid.DraftSource.Mesh.ToString());
	TestEqual(TEXT("Rejected clear requests preserve the field preceding an unknown value"), AfterInvalid.DraftSource.ControlRig.ToString(),
		ValidationDraft.ControlRig.ToString());
	TestEqual(TEXT("Rejected clear requests preserve provider"), AfterInvalid.DraftSource.Provider, BeforeInvalid.DraftSource.Provider);

	// A mesh change follows picker behavior: it clears mesh-bound deformation picks and drops a
	// Control Rig that the current provider cannot use, while preserving animation settings.
	FRigMapperScriptRigSettings Refilled;
	Refilled.Mesh = FSoftObjectPath(TEXT("/Game/Drafts/Source2.Source2"));
	Refilled.Provider = ERigMapperScriptProvider::RawCurves;
	Refilled.ControlRig = FSoftObjectPath(TEXT("/Game/Drafts/ExplicitRig.ExplicitRig"));
	Refilled.PostProcessAnimBlueprint = SourceDraft.PostProcessAnimBlueprint;
	Refilled.PoseAsset = SourceDraft.PoseAsset;
	Refilled.Animation = SourceDraft.Animation;
	Refilled.TimeSeconds = 2.0;
	TestTrue(TEXT("Refill the source draft before clearing its mesh"), Subsystem->SetRigDraft(Definition, true, Refilled, true).bSucceeded);
	const FRigMapperScriptSessionInfo BeforeMeshClear = Subsystem->GetSession(Definition);
	TestTrue(TEXT("The configured source and target drivers remain live before draft mesh clearing"), Session->IsConfigured());
	const FRigMapperAuthoringChannel* SourceChannelBeforeMeshClear = Session->FindChannel(true, NativeCurveNameString);
	const FRigMapperAuthoringChannel* TargetChannelBeforeMeshClear = Session->FindChannel(false, NativeCurveNameString);
	TestNotNull(TEXT("The configured source channel remains available before clearing"), SourceChannelBeforeMeshClear);
	TestNotNull(TEXT("The configured target channel remains available before clearing"), TargetChannelBeforeMeshClear);
	const double SourceValueBeforeMeshClear = SourceChannelBeforeMeshClear ? SourceChannelBeforeMeshClear->Value : 0.0;
	const double TargetValueBeforeMeshClear = TargetChannelBeforeMeshClear ? TargetChannelBeforeMeshClear->Value : 0.0;
	TestEqual(TEXT("The live source driver holds its authored value"), SourceValueBeforeMeshClear, 0.25);
	TestEqual(TEXT("The live target driver holds its authored value"), TargetValueBeforeMeshClear, 0.75);
	if (!TestEqual(TEXT("The configured example remains available before mesh clearing"), SessionState.Examples.Num(), 1))
	{
		return false;
	}
	const FRigMapperPosePair SavedExampleBeforeMeshClear = SessionState.Examples[0];
	const FRigMapperPoseValue* SavedSourceValueBeforeMeshClear = SavedExampleBeforeMeshClear.Source.FindValue(NativeCurveNameString);
	const FRigMapperPoseValue* SavedTargetValueBeforeMeshClear = SavedExampleBeforeMeshClear.TargetReference.FindValue(NativeCurveNameString);
	TestNotNull(TEXT("The saved source example contains its captured curve"), SavedSourceValueBeforeMeshClear);
	TestNotNull(TEXT("The saved target example contains its captured curve"), SavedTargetValueBeforeMeshClear);
	const FRigMapperScriptSessionInfo MeshCleared = Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::Mesh }, BeforeMeshClear.Revision);
	TestTrue(TEXT("Clearing Mesh succeeds"), MeshCleared.bSucceeded);
	TestTrue(TEXT("Mesh is cleared"), MeshCleared.DraftSource.Mesh.IsNull());
	TestTrue(TEXT("Mesh picker behavior clears the mesh-bound post-process pick"), MeshCleared.DraftSource.PostProcessAnimBlueprint.IsNull());
	TestTrue(TEXT("Mesh picker behavior clears the mesh-bound PoseAsset pick"), MeshCleared.DraftSource.PoseAsset.IsNull());
	TestTrue(TEXT("Raw Curves mesh refresh clears the unsupported Control Rig"), MeshCleared.DraftSource.ControlRig.IsNull());
	TestEqual(TEXT("Mesh clearing preserves the provider"), MeshCleared.DraftSource.Provider, Refilled.Provider);
	TestEqual(TEXT("Mesh clearing preserves the animation pick"), MeshCleared.DraftSource.Animation.ToString(), Refilled.Animation.ToString());
	TestEqual(TEXT("Mesh clearing preserves animation sample time"), MeshCleared.DraftSource.TimeSeconds, Refilled.TimeSeconds);
	TestTrue(TEXT("Mesh clearing leaves the target draft untouched"), MeshCleared.DraftTarget.Mesh == TargetDraft.Mesh);
	TestTrue(TEXT("Clearing a draft mesh preserves the actual configured drivers"), MeshCleared.bConfigured && Session->IsConfigured());
	TestTrue(TEXT("Mesh clearing leaves the original configured view model in place"), Subsystem->GetOrCreateSession(Definition) == Session);
	TestEqual(TEXT("Draft clearing preserves the configured source mesh"), MeshCleared.Source.Mesh, NativeSource.Mesh);
	TestEqual(TEXT("Draft clearing preserves the configured target mesh"), MeshCleared.Target.Mesh, NativeTarget.Mesh);
	const FRigMapperAuthoringChannel* SourceChannelAfterMeshClear = Session->FindChannel(true, NativeCurveNameString);
	const FRigMapperAuthoringChannel* TargetChannelAfterMeshClear = Session->FindChannel(false, NativeCurveNameString);
	TestNotNull(TEXT("The configured source driver still exposes its channel after clearing"), SourceChannelAfterMeshClear);
	TestNotNull(TEXT("The configured target driver still exposes its channel after clearing"), TargetChannelAfterMeshClear);
	if (SourceChannelAfterMeshClear)
	{
		TestEqual(TEXT("Draft clearing preserves the live source value"), SourceChannelAfterMeshClear->Value, SourceValueBeforeMeshClear);
	}
	if (TargetChannelAfterMeshClear)
	{
		TestEqual(TEXT("Draft clearing preserves the live target value"), TargetChannelAfterMeshClear->Value, TargetValueBeforeMeshClear);
	}
	if (!TestTrue(TEXT("Draft clearing preserves the saved example count"), SessionState.Examples.Num() == 1))
	{
		return false;
	}
	TestEqual(TEXT("Draft clearing preserves the saved example label"), SessionState.Examples[0].Label, SavedExampleBeforeMeshClear.Label);
	const FRigMapperPoseValue* SavedSourceValueAfterMeshClear = SessionState.Examples[0].Source.FindValue(NativeCurveNameString);
	const FRigMapperPoseValue* SavedTargetValueAfterMeshClear = SessionState.Examples[0].TargetReference.FindValue(NativeCurveNameString);
	TestNotNull(TEXT("The saved source example retains its captured curve"), SavedSourceValueAfterMeshClear);
	TestNotNull(TEXT("The saved target example retains its captured curve"), SavedTargetValueAfterMeshClear);
	if (SavedSourceValueAfterMeshClear && SavedSourceValueBeforeMeshClear)
	{
		TestEqual(TEXT("Draft clearing preserves the saved source example value"),
			SavedSourceValueAfterMeshClear->Value, SavedSourceValueBeforeMeshClear->Value);
	}
	if (SavedTargetValueAfterMeshClear && SavedTargetValueBeforeMeshClear)
	{
		TestEqual(TEXT("Draft clearing preserves the saved target example value"),
			SavedTargetValueAfterMeshClear->Value, SavedTargetValueBeforeMeshClear->Value);
	}

	// The same provider-specific picker side effect applies to Animation Frame.
	FRigMapperScriptRigSettings AnimationFrameDraft;
	AnimationFrameDraft.Mesh = FSoftObjectPath(TEXT("/Game/Drafts/AnimationFrameMesh.Mesh"));
	AnimationFrameDraft.Provider = ERigMapperScriptProvider::AnimationFrame;
	AnimationFrameDraft.ControlRig = FSoftObjectPath(TEXT("/Game/Drafts/AnimationFrameRig.Rig"));
	AnimationFrameDraft.Animation = Refilled.Animation;
	AnimationFrameDraft.TimeSeconds = Refilled.TimeSeconds;
	TestTrue(TEXT("Set the Animation Frame draft before its mesh change"),
		Subsystem->SetRigDraft(Definition, true, AnimationFrameDraft, true).bSucceeded);
	const FRigMapperScriptSessionInfo BeforeAnimationFrameMeshClear = Subsystem->GetSession(Definition);
	const FRigMapperScriptSessionInfo AnimationFrameMeshCleared = Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::Mesh }, BeforeAnimationFrameMeshClear.Revision);
	TestTrue(TEXT("Clearing an Animation Frame mesh succeeds"), AnimationFrameMeshCleared.bSucceeded);
	TestTrue(TEXT("Animation Frame mesh refresh clears the unsupported Control Rig"),
		AnimationFrameMeshCleared.DraftSource.ControlRig.IsNull());
	TestEqual(TEXT("Animation Frame mesh clearing preserves its animation"),
		AnimationFrameMeshCleared.DraftSource.Animation, AnimationFrameDraft.Animation);

	// An already-empty mesh does not cause a picker transition. Its mesh-bound picks are still
	// explicitly cleared, while unrelated fields remain untouched, including on repeated calls.
	TestTrue(TEXT("Animation Frame mesh clear leaves the draft mesh empty"), AnimationFrameMeshCleared.DraftSource.Mesh.IsNull());
	Session->SetDraftProvider(true, ERigMapperAuthoringProvider::RawCurves);
	Session->SetDraftControlRig(true, FSoftObjectPath(TEXT("/Game/Drafts/UnchangedRig.Rig")));
	Session->SetDraftPostProcessAnimBlueprint(true, FSoftObjectPath(TEXT("/Game/Drafts/StalePost.Post_C")));
	Session->SetDraftPoseAsset(true, FSoftObjectPath(TEXT("/Game/Drafts/StalePose.Pose")));
	const FRigMapperScriptSessionInfo BeforeAlreadyEmptyClear = Subsystem->GetSession(Definition);
	const FRigMapperScriptSessionInfo AlreadyEmptyCleared = Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::Mesh }, BeforeAlreadyEmptyClear.Revision);
	TestTrue(TEXT("Clearing Mesh on an already-empty draft succeeds"), AlreadyEmptyCleared.bSucceeded);
	TestTrue(TEXT("Already-empty mesh clear drops the stale post-process pick"), AlreadyEmptyCleared.DraftSource.PostProcessAnimBlueprint.IsNull());
	TestTrue(TEXT("Already-empty mesh clear drops the stale PoseAsset pick"), AlreadyEmptyCleared.DraftSource.PoseAsset.IsNull());
	TestEqual(TEXT("Already-empty mesh clear does not refresh the unrelated Control Rig"),
		AlreadyEmptyCleared.DraftSource.ControlRig.ToString(), FString(TEXT("/Game/Drafts/UnchangedRig.Rig")));
	const FRigMapperScriptSessionInfo RepeatedClear = Subsystem->ClearRigDraftFields(Definition, true,
		{ ERigMapperScriptRigDraftField::Mesh }, AlreadyEmptyCleared.Revision);
	TestTrue(TEXT("Repeated clearing of an already-empty mesh succeeds"), RepeatedClear.bSucceeded);
	TestTrue(TEXT("Repeated mesh clear leaves the post-process pick empty"), RepeatedClear.DraftSource.PostProcessAnimBlueprint.IsNull());
	TestTrue(TEXT("Repeated mesh clear leaves the PoseAsset pick empty"), RepeatedClear.DraftSource.PoseAsset.IsNull());
	TestEqual(TEXT("Repeated mesh clear preserves the unrelated Control Rig"), RepeatedClear.DraftSource.ControlRig,
		AlreadyEmptyCleared.DraftSource.ControlRig);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSubsystemDeadDefinitionTest,
	"RigMapper.CrossRig.Authoring.Subsystem.DeadDefinitionReleasesSession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSubsystemDeadDefinitionTest::RunTest(const FString& Parameters)
{
	URigMapperAuthoringSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Authoring subsystem exists in the editor"), Subsystem))
	{
		return false;
	}
	TWeakPtr<FRigMapperPoseAuthoringViewModel> WeakSession;
	{
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		WeakSession = Subsystem->GetOrCreateSession(Definition);
		if (!TestTrue(TEXT("A session is created"), WeakSession.IsValid()))
		{
			return false;
		}
		// Released outside CloseSession/DeleteDefinition, as a Content Browser delete or package unload would.
		Definition->MarkAsGarbage();
	}
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestFalse(TEXT("Garbage collection releases the dead definition's session without another session call"), WeakSession.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSubsystemReadPurityTest,
	"RigMapper.CrossRig.Authoring.Subsystem.ReadPurityAndMissingWrites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSubsystemReadPurityTest::RunTest(const FString& Parameters)
{
	URigMapperAuthoringSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Authoring subsystem exists in the editor"), Subsystem))
	{
		return false;
	}
	const FString PackageName = TEXT("/Temp/RigMapperReadPurity_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*PackageName);
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(Package, TEXT("Definition"),
		RF_Public | RF_Standalone | RF_Transactional);
	Package->SetDirtyFlag(false);
	TestFalse(TEXT("Read-purity fixture starts in a clean non-transient package"), Package->IsDirty());
	ON_SCOPE_EXIT
	{
		Subsystem->CloseSession(Definition, true);
		Definition->ClearFlags(RF_Public | RF_Standalone);
		Definition->MarkAsGarbage();
		Package->SetDirtyFlag(false);
		Package->MarkAsGarbage();
	};
	const int32 SessionCount = Subsystem->ListSessions().Num();
	const bool bPackageWasDirty = Definition->GetOutermost()->IsDirty();
	const FRigMapperScriptSessionInfo Missing = Subsystem->GetSession(Definition);
	TestFalse(TEXT("An unopened session read reports absence"), Missing.bExists);
	TestTrue(TEXT("Reading absence is a successful operation"), Missing.bSucceeded);
	TestTrue(TEXT("An absent read still identifies its definition"), Missing.Definition == Definition);
	TestEqual(TEXT("Reading absent channels returns no channels"), Subsystem->ListChannels(Definition, true).Num(), 0);
	TestEqual(TEXT("Read verbs do not register a session"), Subsystem->ListSessions().Num(), SessionCount);
	TestNull(TEXT("Read verbs do not create an editor graph"), Definition->EditorGraph.Get());
	TestEqual(TEXT("Read verbs do not dirty the definition package"), Definition->GetOutermost()->IsDirty(), bPackageWasDirty);

	const FRigMapperScriptRigSettings Settings;
	const TArray<FRigMapperScriptSessionInfo> Failures = {
		Subsystem->ConfigureRigs(Definition, Settings, Settings),
		Subsystem->SetChannelValues(Definition, true, {}),
		Subsystem->SetChannelsIncluded(Definition, true, {}, true),
		Subsystem->SetRule(Definition, ERigMapperScriptRule::Independent),
		Subsystem->ResetPose(Definition, true),
		Subsystem->AddExample(Definition, TEXT("Example")),
		Subsystem->UpdateExample(Definition, TEXT("Example")),
		Subsystem->RenameExample(Definition, TEXT("Example"), TEXT("Renamed")),
		Subsystem->StartNewExample(Definition),
		Subsystem->RecallExample(Definition, TEXT("Example")),
		Subsystem->StartNewMappingGroup(Definition),
		Subsystem->ReviewProposal(Definition),
		Subsystem->CommitProposal(Definition),
		Subsystem->SaveSession(Definition, TEXT("")),
		Subsystem->LoadSession(Definition, TEXT(""))
	};
	for (const FRigMapperScriptSessionInfo& Failure : Failures)
	{
		TestFalse(TEXT("Missing-session writes report failure"), Failure.bSucceeded);
		TestFalse(TEXT("Missing-session writes do not report existence"), Failure.bExists);
		TestTrue(TEXT("Missing-session writes explain explicit OpenSession requirement"), Failure.Status.Contains(TEXT("OpenSession first")));
	}
	TestEqual(TEXT("Rejected writes do not register a session"), Subsystem->ListSessions().Num(), SessionCount);
	TestNull(TEXT("Rejected writes do not create an editor graph"), Definition->EditorGraph.Get());
	TestEqual(TEXT("Rejected writes do not dirty the definition package"), Definition->GetOutermost()->IsDirty(), bPackageWasDirty);
	TestTrue(TEXT("Closing an already absent session is idempotent"), Subsystem->CloseSession(Definition));
	const FRigMapperScriptSessionInfo DefaultInfo;
	TestFalse(TEXT("Default session info does not claim existence"), DefaultInfo.bExists);
	TestFalse(TEXT("Default session info does not claim success"), DefaultInfo.bSucceeded);
	TestFalse(TEXT("Opening a null definition reports failure"), Subsystem->OpenSession(nullptr).bSucceeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSubsystemCommitTransactionTest,
	"RigMapper.CrossRig.Authoring.Subsystem.CommitTransaction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSubsystemCommitTransactionTest::RunTest(const FString& Parameters)
{
	URigMapperAuthoringSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Authoring subsystem exists in the editor"), Subsystem))
	{
		return false;
	}
	if (!GEditor || GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED isolated commit transaction assertions: an idle editor is required."));
		return true;
	}
	// Never reset or consume the interactive editor's undo history.
	UTransactor* Previous = GEditor->Trans;
	UTransBuffer* Buffer = NewObject<UTransBuffer>();
	Buffer->Initialize(4 * 1024 * 1024);
	GEditor->Trans = Buffer;
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transactional);
	ON_SCOPE_EXIT
	{
		Subsystem->CloseSession(Definition, true);
		GEditor->Trans = Previous;
	};
	// Definition order deliberately differs from the graph's output-first traversal order.
	Definition->Inputs.Add(TEXT("UnusedInput"));
	Definition->Inputs.Add(TEXT("ExistingInput"));
	Definition->Outputs.Add(TEXT("ExistingOutput"), TEXT("ExistingInput"));
	Subsystem->OpenSession(Definition);
	const FRigMapperScriptSessionInfo Failed = Subsystem->CommitProposal(Definition);
	TestFalse(TEXT("Commit without a reviewed proposal reports failure"), Failed.bSucceeded);
	TestFalse(TEXT("Failed commit creates no undo entry"), Buffer->CanUndo());
	TestEqual(TEXT("Failed commit leaves the private undo queue empty"), Buffer->GetQueueLength(), 0);

	// The facade requires real preview drivers to compare a proposal. This mesh-free regression
	// exercises the same outer transaction around the graph service and definition application,
	// not a successful facade commit. End-to-end reviewed headless commit remains asset-backed coverage.
	FRigMapperPoseAuthoringSession Session;
	FRigMapperAuthoringChannel& Input = Session.Source.Channels.AddDefaulted_GetRef();
	Input.Name = TEXT("A");
	Input.bIncluded = true;
	Session.Source.Neutral.SetValue(TEXT("A"), 0.0);
	FRigMapperAuthoringChannel& Output = Session.Target.Channels.AddDefaulted_GetRef();
	Output.Name = TEXT("Y");
	Output.bIncluded = true;
	Session.Target.Neutral.SetValue(TEXT("Y"), 0.0);
	FRigMapperPosePair& Pair = Session.Examples.AddDefaulted_GetRef();
	Pair.Source.SetValue(TEXT("A"), 1.0);
	Pair.TargetReference.SetValue(TEXT("Y"), 2.0);
	FRigMapperPoseMappingProposal Proposal;
	FString Error;
	if (!TestTrue(TEXT("Synthetic proposal builds"), FRigMapperPoseMappingService::BuildProposal(Session, Proposal, Error)))
	{
		AddError(Error);
		return false;
	}
	URigMapperDefinitionEditorGraph* Graph = CastChecked<URigMapperDefinitionEditorGraph>(Definition->EditorGraph);
	URigMapperDefinitionEditorGraphNode* ExistingInput = Graph->FindFeatureNodeByName(TEXT("ExistingInput"));
	URigMapperDefinitionEditorGraphNode* ExistingOutput = Graph->FindOutputNodeByName(TEXT("ExistingOutput"));
	if (!TestNotNull(TEXT("Existing input is in the graph"), ExistingInput)
		|| !TestNotNull(TEXT("Existing output is in the graph"), ExistingOutput))
	{
		return false;
	}
	ExistingInput->NodePosX = 1234;
	const int32 BeforeNodes = Graph->Nodes.Num();
	const uint32 BeforeHash = Definition->ComputeContentHash();
	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>();
	Graph->ApplyToDefinition(Scratch);
	const uint32 BeforeGraphHash = Scratch->ComputeContentHash();
	// Inputs are runtime-indexed by array position, so the compiled graph keeps the definition's input order.
	if (TestEqual(TEXT("Compiled graph has both inputs"), Scratch->Inputs.Num(), 2))
	{
		TestEqual(TEXT("Compiled graph keeps the first definition input first"), Scratch->Inputs[0], FString(TEXT("UnusedInput")));
		TestEqual(TEXT("Compiled graph keeps the second definition input second"), Scratch->Inputs[1], FString(TEXT("ExistingInput")));
	}
	TestEqual(TEXT("Compiled graph matches the definition"), BeforeGraphHash, BeforeHash);
	Graph->RecomputeDefinitionOutOfSync();
	TestFalse(TEXT("Order-only differences do not mark the initial graph unapplied"), Graph->IsDefinitionOutOfSync());
	// Match an open toolkit's definition-updated listener too: definition PostEditUndo may notify
	// before the graph's PostEditUndo. Matching restored content must not trigger a graph rebuild.
	const FDelegateHandle UpdatedHandle = Definition->OnRigMapperDefinitionUpdated.AddLambda([Graph]()
	{
		Graph->SyncGraphFromDefinition();
	});
	ON_SCOPE_EXIT
	{
		Definition->OnRigMapperDefinitionUpdated.Remove(UpdatedHandle);
	};
	{
		FScopedTransaction Transaction(NSLOCTEXT("RigMapperAuthoringSubsystemTests", "CommitPoseMapping", "Apply Pose Mapping"));
		if (!TestTrue(TEXT("Synthetic proposal applies"), FRigMapperPoseMappingService::ApplyProposal(Graph, Proposal, false, Error)))
		{
			Transaction.Cancel();
			AddError(Error);
			return false;
		}
		Definition->Modify();
		Graph->ApplyToDefinition();
		Definition->InvalidateCache();
	}
	const uint32 AppliedHash = Definition->ComputeContentHash();
	TArray<UEdGraphNode*> AppliedNodes;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		AppliedNodes.Add(Node);
	}
	TestTrue(TEXT("Synthetic commit changes runtime definition"), AppliedHash != BeforeHash);
	TestEqual(TEXT("Graph and runtime definition changes occupy one undo entry"), Buffer->GetQueueLength(), 1);
	if (!TestTrue(TEXT("Synthetic headless transaction undoes"), Buffer->Undo()))
	{
		return false;
	}
	TestNull(TEXT("Undo retires generated input lookup without a toolkit"), Graph->FindFeatureNodeByName(TEXT("A")));
	TestNull(TEXT("Undo retires generated output lookup without a toolkit"), Graph->FindOutputNodeByName(TEXT("Y")));
	Graph->SyncGraphFromDefinition();
	TestTrue(TEXT("Reopen synchronization preserves the unrelated input identity"),
		Graph->FindFeatureNodeByName(TEXT("ExistingInput")) == ExistingInput);
	TestTrue(TEXT("Reopen synchronization preserves the unrelated output identity"),
		Graph->FindOutputNodeByName(TEXT("ExistingOutput")) == ExistingOutput);
	TestEqual(TEXT("Reopen synchronization preserves layout"), ExistingInput->NodePosX, 1234);
	TestFalse(TEXT("Headless undo leaves matching graph and definition applied"), Graph->IsDefinitionOutOfSync());
	Graph->ApplyToDefinition(Scratch);
	TestEqual(TEXT("Undo restores runtime definition content and original order"), Definition->ComputeContentHash(), BeforeHash);
	TestEqual(TEXT("Undo restores compiled graph content"), Scratch->ComputeContentHash(), BeforeGraphHash);
	TestEqual(TEXT("Undo removes all generated graph nodes"), Graph->Nodes.Num(), BeforeNodes);
	if (!TestTrue(TEXT("Synthetic headless transaction redoes"), Buffer->Redo()))
	{
		return false;
	}
	TestEqual(TEXT("Redo restores the node count"), Graph->Nodes.Num(), AppliedNodes.Num());
	for (int32 Index = 0; Index < AppliedNodes.Num() && Index < Graph->Nodes.Num(); ++Index)
	{
		TestTrue(TEXT("Redo preserves every node identity and its array position"), Graph->Nodes[Index] == AppliedNodes[Index]);
		URigMapperDefinitionEditorGraphNode* Node = CastChecked<URigMapperDefinitionEditorGraphNode>(Graph->Nodes[Index]);
		TArray<UEdGraphPin*> ExpectedInputPins;
		UEdGraphPin* ExpectedOutputPin = nullptr;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin->Direction == EGPD_Input)
			{
				ExpectedInputPins.Add(Pin);
			}
			else if (Pin->Direction == EGPD_Output && !ExpectedOutputPin)
			{
				ExpectedOutputPin = Pin;
			}
		}
		TestTrue(TEXT("Redo repairs cached input pin addresses"), Node->GetInputPins() == ExpectedInputPins);
		TestTrue(TEXT("Redo repairs cached output pin addresses"), Node->GetOutputPin() == ExpectedOutputPin);
	}
	TestTrue(TEXT("Redo keeps the unrelated input identity"), Graph->FindFeatureNodeByName(TEXT("ExistingInput")) == ExistingInput);
	TestEqual(TEXT("Redo keeps the unrelated input layout"), ExistingInput->NodePosX, 1234);
	Graph->ApplyToDefinition(Scratch);
	TestNotNull(TEXT("Redo restores generated input lookup without a toolkit"), Graph->FindFeatureNodeByName(TEXT("A")));
	TestNotNull(TEXT("Redo restores generated output lookup without a toolkit"), Graph->FindOutputNodeByName(TEXT("Y")));
	TestEqual(TEXT("Redo restores runtime definition content"), Definition->ComputeContentHash(), AppliedHash);
	TestEqual(TEXT("Redo restores compiled graph content, including unrelated links"), Scratch->ComputeContentHash(), AppliedHash);
	if (Scratch->ComputeContentHash() != AppliedHash)
	{
		FString DefinitionJson;
		FString GraphJson;
		Definition->ExportAsJsonString(DefinitionJson);
		Scratch->ExportAsJsonString(GraphJson);
		AddInfo(TEXT("Expected definition: ") + DefinitionJson);
		AddInfo(TEXT("Restored graph: ") + GraphJson);
	}

	// A normal graph-only edit followed by save still needs to show unapplied after undo.
	{
		FScopedTransaction Transaction(NSLOCTEXT("RigMapperAuthoringSubsystemTests", "AddGraphInput", "Add RigMapper Input"));
		Graph->Modify();
		Graph->CreateGraphNode(ERigMapperFeatureType::Input, nullptr, FVector2f::ZeroVector, false, TEXT("UnappliedInput"));
	}
	Graph->ApplyToDefinition();
	const uint32 SavedHash = Definition->ComputeContentHash();
	if (!TestTrue(TEXT("Saved graph-only edit undoes"), Buffer->Undo()))
	{
		return false;
	}
	Graph->ApplyToDefinition(Scratch);
	TestTrue(TEXT("Undo after save detects unapplied graph content"), Graph->IsDefinitionOutOfSync());
	TestEqual(TEXT("Undo does not roll back a nontransactional save"), Definition->ComputeContentHash(), SavedHash);
	TestEqual(TEXT("Undo restores pre-save graph content"), Scratch->ComputeContentHash(), AppliedHash);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSubsystemToolParityTest,
	"RigMapper.CrossRig.Authoring.Subsystem.ToolParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSubsystemToolParityTest::RunTest(const FString& Parameters)
{
	URigMapperAuthoringSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Authoring subsystem exists in the editor"), Subsystem))
	{
		return false;
	}
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	ON_SCOPE_EXIT
	{
		Subsystem->CloseSession(Definition, true);
	};
	TestFalse(TEXT("Mapping name edits need an open session"), Subsystem->SetMappingLabel(Definition, TEXT("Brows")).bSucceeded);
	const FRigMapperScriptSessionInfo Opened = Subsystem->OpenSession(Definition);
	TestFalse(TEXT("A new session reports no custom neutral"), Opened.bHasCustomNeutral);
	TestFalse(TEXT("A new session reports no frozen source frame"), Opened.bSourceFrameFrozen);
	TestFalse(TEXT("A new session reports no frozen target frame"), Opened.bTargetFrameFrozen);

	// Mapping name: stale revisions and empty names are rejected; a valid name is reported by GetSession.
	TestTrue(TEXT("A stale SetMappingLabel revision is rejected"),
		Subsystem->SetMappingLabel(Definition, TEXT("Brows"), Opened.Revision + 5).Status.Contains(TEXT("changed since revision")));
	const FRigMapperScriptSessionInfo EmptyName = Subsystem->SetMappingLabel(Definition, TEXT("   "));
	TestFalse(TEXT("An empty mapping name is rejected"), EmptyName.bSucceeded);
	TestEqual(TEXT("A rejected name keeps the revision"), EmptyName.Revision, Opened.Revision);
	const FRigMapperScriptSessionInfo Named = Subsystem->SetMappingLabel(Definition, TEXT("  Brows  "), Opened.Revision);
	TestTrue(TEXT("A valid mapping name is accepted"), Named.bSucceeded);
	TestEqual(TEXT("The mapping name is trimmed and reported"), Named.MappingLabel, FString(TEXT("Brows")));
	TestTrue(TEXT("Naming the mapping marks the session dirty"), Named.bDirty);

	// Verbs that need live rigs explain what is missing instead of failing silently.
	TArray<FRigMapperScriptChannelValue> Weights;
	FRigMapperScriptChannelValue& Weight = Weights.AddDefaulted_GetRef();
	Weight.Name = TEXT("jaw");
	Weight.Value = 2.0;
	TestTrue(TEXT("Mixer weights without rigs ask for ConfigureRigs"),
		Subsystem->SetMixerWeights(Definition, Weights).Status.Contains(TEXT("ConfigureRigs")));
	TestFalse(TEXT("Sampling without rigs reports failure"), Subsystem->SampleAnimationFrame(Definition, true, 0.5).bSucceeded);
	TestFalse(TEXT("Freezing without rigs reports failure"), Subsystem->FreezeAnimationFrame(Definition, true).bSucceeded);
	TestFalse(TEXT("Set Neutral without rigs reports failure"), Subsystem->SetCurrentPoseAsNeutral(Definition).bSucceeded);
	TestFalse(TEXT("Revert Neutral without rigs reports failure"), Subsystem->RevertNeutralToRest(Definition).bSucceeded);
	TestEqual(TEXT("Rejected rig verbs leave the revision unchanged"), Subsystem->GetSession(Definition).Revision, Named.Revision);

	// The full matcher config is validated before use because script callers bypass the editor's clamps.
	// The subsystem only returns an empty list, which the missing rigs would also cause, so check the
	// validation itself for every clamped field.
	TestTrue(TEXT("The default matcher config is valid"), FRigMapperSemanticMatcherConfig().IsValid());
	{
		FRigMapperSemanticMatcherConfig Config;
		Config.MinConfidence = 1.5;
		TestFalse(TEXT("MinConfidence above 1 is invalid"), Config.IsValid());
		Config.MinConfidence = std::numeric_limits<double>::quiet_NaN();
		TestFalse(TEXT("A NaN MinConfidence is invalid"), Config.IsValid());
	}
	{
		FRigMapperSemanticMatcherConfig Config;
		Config.UnmatchedSidePenalty = -0.1;
		TestFalse(TEXT("A negative UnmatchedSidePenalty is invalid"), Config.IsValid());
		Config.UnmatchedSidePenalty = 2.0;
		TestFalse(TEXT("UnmatchedSidePenalty above 1 is invalid"), Config.IsValid());
	}
	{
		FRigMapperSemanticMatcherConfig Config;
		Config.MaxAlternativesPerTarget = -1;
		TestFalse(TEXT("Negative MaxAlternativesPerTarget is invalid"), Config.IsValid());
	}
	FRigMapperSemanticMatcherConfig BadConfig;
	BadConfig.UnmatchedSidePenalty = 2.0;
	TestEqual(TEXT("An out-of-range matcher config returns nothing"),
		Subsystem->SuggestChannelMatchesWithConfig(Definition, { TEXT("jaw_open") }, BadConfig).Num(), 0);
	TestEqual(TEXT("A valid matcher config before configure returns nothing"),
		Subsystem->SuggestChannelMatchesWithConfig(Definition, { TEXT("jaw_open") }, FRigMapperSemanticMatcherConfig()).Num(), 0);

	// Remove Example deletes the fitting evidence and its paired full-pose replay by exact name.
	const TSharedPtr<FRigMapperPoseAuthoringViewModel> Session = Subsystem->GetOrCreateSession(Definition);
	FRigMapperPoseAuthoringSession& Fixture = const_cast<FRigMapperPoseAuthoringSession&>(Session->GetSession());
	Fixture.Examples.AddDefaulted_GetRef().Label = TEXT("Keep");
	Fixture.Examples.AddDefaulted_GetRef().Label = TEXT("Drop");
	Fixture.ExampleReplays.AddDefaulted_GetRef().Label = TEXT("Keep");
	Fixture.ExampleReplays.AddDefaulted_GetRef().Label = TEXT("Drop");
	const int64 BeforeRemove = Subsystem->GetSession(Definition).Revision;
	TestTrue(TEXT("A stale RemoveExample revision is rejected"),
		Subsystem->RemoveExample(Definition, TEXT("Drop"), BeforeRemove + 1).Status.Contains(TEXT("changed since revision")));
	TestTrue(TEXT("RemoveExample looks up an exact case-sensitive label"),
		Subsystem->RemoveExample(Definition, TEXT("drop")).Status.Contains(TEXT("No example has the exact name")));
	TestEqual(TEXT("Rejected removals keep both examples"), Fixture.Examples.Num(), 2);
	const FRigMapperScriptSessionInfo Removed = Subsystem->RemoveExample(Definition, TEXT("Drop"), BeforeRemove);
	TestTrue(TEXT("RemoveExample succeeds for an exact label"), Removed.bSucceeded);
	TestTrue(TEXT("RemoveExample advances the revision"), Removed.Revision > BeforeRemove);
	TestTrue(TEXT("Only the named example remains"), Removed.ExampleLabels == TArray<FString>({ TEXT("Keep") }));
	if (TestEqual(TEXT("The paired replay is removed with its example"), Fixture.ExampleReplays.Num(), 1))
	{
		TestEqual(TEXT("The other example's replay is kept"), Fixture.ExampleReplays[0].Label, FString(TEXT("Keep")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSubsystemPythonTest,
	"RigMapper.CrossRig.Authoring.Subsystem.PythonExposure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSubsystemPythonTest::RunTest(const FString& Parameters)
{
	URigMapperAuthoringSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Authoring subsystem exists in the editor"), Subsystem))
	{
		return false;
	}

	const TArray<FName> Expected =
	{
		TEXT("GetSession"),
		TEXT("OpenSession"),
		TEXT("ListSessions"),
		TEXT("ResolveRigSetup"),
		TEXT("ListChannels"),
		TEXT("ConfigureRigs"),
		TEXT("SetRigDraft"),
		TEXT("ClearRigDraftFields"),
		TEXT("ConfigureRigsFromDrafts"),
		TEXT("SuggestChannelMatches"),
		TEXT("SuggestChannelMatchesWithConfig"),
		TEXT("SetChannelValues"),
		TEXT("SetChannelsIncluded"),
		TEXT("SetRule"),
		TEXT("ResetPose"),
		TEXT("SetMixerWeights"),
		TEXT("SetMappingLabel"),
		TEXT("SampleAnimationFrame"),
		TEXT("FreezeAnimationFrame"),
		TEXT("SetCurrentPoseAsNeutral"),
		TEXT("RevertNeutralToRest"),
		TEXT("AddExample"),
		TEXT("UpdateExample"),
		TEXT("RenameExample"),
		TEXT("RemoveExample"),
		TEXT("StartNewExample"),
		TEXT("RecallExample"),
		TEXT("StartNewMappingGroup"),
		TEXT("ReviewProposal"),
		TEXT("GetProposal"),
		TEXT("CommitProposal"),
		TEXT("SaveSession"),
		TEXT("LoadSession"),
		TEXT("CloseSession")
	};
	for (const FName& Verb : Expected)
	{
		const UFunction* Function = URigMapperAuthoringSubsystem::StaticClass()->FindFunctionByName(Verb);
		if (!TestNotNull(*FString::Printf(TEXT("%s is reflected"), *Verb.ToString()), Function))
		{
			continue;
		}
#if WITH_METADATA
		TestTrue(*FString::Printf(TEXT("%s is callable from Python"), *Verb.ToString()), Function->HasMetaData(TEXT("PythonCallable")));
#endif
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSubsystemRigSetupTest,
	"RigMapper.CrossRig.Authoring.Subsystem.ResolveRigSetup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSubsystemRigSetupTest::RunTest(const FString& Parameters)
{
	URigMapperAuthoringSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Authoring subsystem exists in the editor"), Subsystem))
	{
		return false;
	}
	const FRigMapperScriptRigSetup Empty = Subsystem->ResolveRigSetup(FRigMapperScriptRigSettings());
	TestTrue(TEXT("Settings without a mesh fail preflight with a reason"), Empty.PreflightError.Contains(TEXT("skeletal mesh")));

	USkeleton* Skeleton = NewObject<USkeleton>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	USkeletalMesh* Mesh = NewObject<USkeletalMesh>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	Mesh->SetSkeleton(Skeleton);
	Mesh->SetPostProcessAnimBlueprint(UAnimInstance::StaticClass());
	const FSoftObjectPath MeshPath(Mesh);
	ON_SCOPE_EXIT
	{
		UE::RigMapper::PoseAuthoring::InvalidateMeshDefaults(MeshPath);
	};
	FRigMapperScriptRigSettings Settings;
	Settings.Mesh = MeshPath;
	const FRigMapperScriptRigSetup Resolved = Subsystem->ResolveRigSetup(Settings);
	TestEqual(TEXT("The mesh's post-process AnimBlueprint is filled in, as in the Pose Pairs tab"),
		Resolved.Settings.PostProcessAnimBlueprint.ToString(), FSoftObjectPath(UAnimInstance::StaticClass()).ToString());
	TestTrue(TEXT("Resolved settings pass preflight"), Resolved.PreflightError.IsEmpty());
	TestTrue(TEXT("The summary says the post-process came from the mesh"), Resolved.Summary.Contains(TEXT("(from mesh)")));

	FRigMapperScriptRigSettings Explicit = Settings;
	Explicit.PostProcessAnimBlueprint = FSoftObjectPath(TEXT("/Game/Test/Explicit.Explicit"));
	TestEqual(TEXT("A field the caller set is kept"),
		Subsystem->ResolveRigSetup(Explicit).Settings.PostProcessAnimBlueprint.ToString(), Explicit.PostProcessAnimBlueprint.ToString());
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSubsystemEndToEndTest,
	"RigMapper.CrossRig.Authoring.Subsystem.EndToEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSubsystemEndToEndTest::RunTest(const FString& Parameters)
{
	if (!GEditor)
	{
		AddWarning(TEXT("SKIPPED end-to-end session: GEditor is required."));
		return true;
	}
	URigMapperAuthoringSubsystem* Subsystem = GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>();
	USkeletalMesh* SourceMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	USkeletalMesh* TargetMesh = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP"));
	if (!TestNotNull(TEXT("Authoring subsystem exists in the editor"), Subsystem)
		|| !TestTrue(TEXT("Engine source mesh loads with a skeleton"), SourceMesh && SourceMesh->GetSkeleton())
		|| !TestTrue(TEXT("Engine target mesh loads with a skeleton"), TargetMesh && TargetMesh->GetSkeleton()))
	{
		return false;
	}

	USkeleton* SourceSkeleton = SourceMesh->GetSkeleton();
	USkeleton* TargetSkeleton = TargetMesh->GetSkeleton();
	// A loaded mirror data table for either skeleton can add rows for the test curves that removing the curves
	// does not take out again, so the test would leave that table changed.
	for (TObjectIterator<UMirrorDataTable> It; It; ++It)
	{
		if (It->Skeleton == SourceSkeleton || It->Skeleton == TargetSkeleton)
		{
			AddWarning(FString::Printf(TEXT("SKIPPED end-to-end session: mirror data table %s uses an engine test skeleton."),
				*It->GetPathName()));
			return true;
		}
	}
	if (GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED end-to-end session: an idle editor is required."));
		return true;
	}
	// The commit and the curve metadata removal both transact; keep them out of the interactive editor's undo
	// history, where undoing would bring the test curves back onto the engine skeletons. The displaced buffer is
	// no longer referenced by GEditor, so hold it until it is restored.
	const TStrongObjectPtr<UTransactor> Previous(GEditor->Trans);
	const TStrongObjectPtr<UTransBuffer> Buffer(NewObject<UTransBuffer>());
	Buffer->Initialize(4 * 1024 * 1024);
	GEditor->Trans = Buffer.Get();

	// Raw-curve rigs expose the skeleton's curve metadata. The engine skeletons have none, so add it in memory and
	// remove it again, leaving the packages as clean as they were.
	const FString SourceCurve = TEXT("RigMapperTestSrcJawOpen");
	const FString TargetCurve = TEXT("RigMapperTestTgtJawOpen");
	const bool bSourceWasDirty = SourceSkeleton->GetPackage()->IsDirty();
	const bool bTargetWasDirty = TargetSkeleton->GetPackage()->IsDirty();
	// Only metadata this test added is removed; an existing entry is someone else's. Adding a curve also attaches a
	// metadata object to a skeleton without one, which must be detached again.
	const bool bSourceHadMetaData = SourceSkeleton->GetAssetUserData<UAnimCurveMetaData>() != nullptr;
	const bool bTargetHadMetaData = TargetSkeleton->GetAssetUserData<UAnimCurveMetaData>() != nullptr;
	const bool bAddedSourceCurve = SourceSkeleton->AddCurveMetaData(FName(*SourceCurve), false);
	const bool bAddedTargetCurve = TargetSkeleton->AddCurveMetaData(FName(*TargetCurve), false);
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	ON_SCOPE_EXIT
	{
		Subsystem->CloseSession(Definition, true);
		if (bAddedSourceCurve)
		{
			SourceSkeleton->RemoveCurveMetaData(FName(*SourceCurve));
		}
		if (bAddedTargetCurve)
		{
			TargetSkeleton->RemoveCurveMetaData(FName(*TargetCurve));
		}
		if (!bSourceHadMetaData)
		{
			SourceSkeleton->RemoveUserDataOfClass(UAnimCurveMetaData::StaticClass());
		}
		if (!bTargetHadMetaData && TargetSkeleton != SourceSkeleton)
		{
			TargetSkeleton->RemoveUserDataOfClass(UAnimCurveMetaData::StaticClass());
		}
		SourceSkeleton->GetPackage()->SetDirtyFlag(bSourceWasDirty);
		TargetSkeleton->GetPackage()->SetDirtyFlag(bTargetWasDirty);
		GEditor->Trans = Previous.Get();
		Buffer->Reset(NSLOCTEXT("RigMapperAuthoringSubsystemTests", "DiscardEndToEndUndo", "Discard test undo history"));
	};

	FRigMapperScriptRigSettings Source;
	Source.Mesh = FSoftObjectPath(SourceMesh);
	FRigMapperScriptRigSettings Target;
	Target.Mesh = FSoftObjectPath(TargetMesh);
	TestTrue(TEXT("Open the session"), Subsystem->OpenSession(Definition).bSucceeded);
	const FRigMapperScriptSessionInfo Configured = Subsystem->ConfigureRigs(Definition, Source, Target, -1, true);
	if (!TestTrue(*FString::Printf(TEXT("Raw-curve rigs configure: %s"), *Configured.Status), Configured.bSucceeded))
	{
		return false;
	}
	const auto HasChannel = [](const TArray<FRigMapperScriptChannelInfo>& Channels, const FString& Name)
	{
		return Channels.ContainsByPredicate([&Name](const FRigMapperScriptChannelInfo& Channel)
		{
			return Channel.Name == Name;
		});
	};
	TestTrue(TEXT("The source lists the skeleton curve"), HasChannel(Subsystem->ListChannels(Definition, true), SourceCurve));
	TestTrue(TEXT("The target lists the skeleton curve"), HasChannel(Subsystem->ListChannels(Definition, false), TargetCurve));

	const auto MakeValue = [](const FString& Name, double Value)
	{
		FRigMapperScriptChannelValue ChannelValue;
		ChannelValue.Name = Name;
		ChannelValue.Value = Value;
		return TArray<FRigMapperScriptChannelValue>({ ChannelValue });
	};
	// AddExample clears the selection for the next example, so each example selects its channels again.
	const auto AddPosedExample = [&](const FString& Label, double SourceValue, double TargetValue)
	{
		Subsystem->SetChannelsIncluded(Definition, true, { SourceCurve }, true);
		Subsystem->SetChannelsIncluded(Definition, false, { TargetCurve }, true);
		TestTrue(*FString::Printf(TEXT("Pose the source for %s"), *Label),
			Subsystem->SetChannelValues(Definition, true, MakeValue(SourceCurve, SourceValue)).bSucceeded);
		TestTrue(*FString::Printf(TEXT("Pose the target for %s"), *Label),
			Subsystem->SetChannelValues(Definition, false, MakeValue(TargetCurve, TargetValue)).bSucceeded);
		return Subsystem->AddExample(Definition, Label);
	};
	TestTrue(TEXT("Set the mapping label"), Subsystem->SetMappingLabel(Definition, TEXT("Jaw")).bSucceeded);
	TestTrue(TEXT("Add the first example"), AddPosedExample(TEXT("Open"), 1.0, 0.8).bSucceeded);
	TestTrue(TEXT("Add a second example"), AddPosedExample(TEXT("Temp"), 0.5, 0.4).bSucceeded);
	TestTrue(TEXT("Rename an example"), Subsystem->RenameExample(Definition, TEXT("Temp"), TEXT("Temp2")).bSucceeded);
	const FRigMapperScriptSessionInfo Removed = Subsystem->RemoveExample(Definition, TEXT("Temp2"));
	TestTrue(TEXT("Remove an example"), Removed.bSucceeded);
	TestTrue(TEXT("Only the first example remains"), Removed.ExampleLabels == TArray<FString>({ TEXT("Open") }));
	TestTrue(TEXT("Recall an example"), Subsystem->RecallExample(Definition, TEXT("Open")).bSucceeded);
	TestFalse(TEXT("The neutral is locked while examples exist"), Subsystem->SetCurrentPoseAsNeutral(Definition).bSucceeded);
	TestFalse(TEXT("A manual blend needs more than one source candidate"),
		Subsystem->SetRule(Definition, ERigMapperScriptRule::CombinedExpression).bSucceeded);

	TestFalse(TEXT("No proposal before review"), Subsystem->GetProposal(Definition).bHasProposal);
	const FRigMapperScriptSessionInfo Reviewed = Subsystem->ReviewProposal(Definition);
	TestTrue(*FString::Printf(TEXT("Review proposes a mapping: %s"), *Reviewed.Status), Reviewed.bSucceeded && Reviewed.bHasProposal);
	const FRigMapperScriptProposalInfo Proposal = Subsystem->GetProposal(Definition);
	TestTrue(*FString::Printf(TEXT("GetProposal returns the reviewed proposal: %s"), *Proposal.Status),
		Proposal.bSucceeded && Proposal.bHasProposal);
	TestTrue(TEXT("The proposal can be committed"), Proposal.bCanCommit);
	TestEqual(TEXT("The proposal carries the session revision"), Proposal.Revision, Reviewed.Revision);
	TestTrue(TEXT("The proposal has a mapping group"), Proposal.GroupId.IsValid());
	TestTrue(TEXT("The proposal reads the source curve"), Proposal.Inputs.Contains(SourceCurve));
	const FRigMapperScriptProposalOutput* ProposedOutput = Proposal.Outputs.FindByPredicate(
		[&TargetCurve](const FRigMapperScriptProposalOutput& Output)
		{
			return Output.Output == TargetCurve;
		});
	if (TestNotNull(TEXT("The proposal drives the target curve"), ProposedOutput))
	{
		const FString& Driver = ProposedOutput->Driver;
		const bool bDriverIsProposed = Proposal.Inputs.Contains(Driver)
			|| Proposal.Features.WeightedSums.ContainsByPredicate([&Driver](const FRigMapperWsFeature& Feature)
			{
				return Feature.Name == Driver;
			})
			|| Proposal.Features.SDKs.ContainsByPredicate([&Driver](const FRigMapperSdkFeature& Feature)
			{
				return Feature.Name == Driver;
			})
			|| Proposal.Features.MathOps.ContainsByPredicate([&Driver](const FRigMapperMathFeature& Feature)
			{
				return Feature.Name == Driver;
			});
		TestTrue(*FString::Printf(TEXT("The target's driver '%s' is part of the proposal"), *Driver), bDriverIsProposed);
	}
	const FRigMapperScriptSessionInfo Committed = Subsystem->CommitProposal(Definition, true, Proposal.Revision);
	TestTrue(*FString::Printf(TEXT("Commit succeeds: %s"), *Committed.Status), Committed.bSucceeded);
	TestTrue(TEXT("The committed definition reads the source curve"), Definition->Inputs.Contains(SourceCurve));
	TestTrue(TEXT("The committed definition drives the target curve"), Definition->Outputs.Contains(TargetCurve));
	// A connected but wrong mapping would pass the checks above; it must reproduce the recorded example.
	TestTrue(TEXT("The committed definition validates"), Definition->Validate());
	FRigMapperProcessor Processor(Definition);
	if (TestTrue(TEXT("The committed definition compiles"), Processor.IsValid()))
	{
		TArray<FName> OutputNames;
		FRigMapperProcessor::FPoseValues OutputValues;
		TestTrue(TEXT("The committed definition evaluates"),
			Processor.EvaluateFrame({ FName(*SourceCurve) }, { 1.0f }, OutputNames, OutputValues));
		const int32 TargetIndex = OutputNames.IndexOfByKey(FName(*TargetCurve));
		if (TestTrue(TEXT("The evaluation outputs the target curve"), OutputValues.IsValidIndex(TargetIndex)
			&& OutputValues[TargetIndex].IsSet()))
		{
			TestEqual(TEXT("The committed mapping reproduces the recorded example"), OutputValues[TargetIndex].GetValue(), 0.8f, 1.e-3f);
		}
	}
	// The compiled mapping is cached by path, which would outlive this transient definition.
	Definition->InvalidateCache();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
