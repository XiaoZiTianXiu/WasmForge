// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperPoseAuthoringViewModel.h"

#include <atomic>

#include "Animation/DebugSkelMeshComponent.h"
#include "CrossRig/RigMapperAuthoringSetupResolver.h"
#include "CrossRig/RigMapperCrossRigTypes.h"
#include "CrossRig/RigMapperPoseAuthoringDriver.h"
#include "CrossRig/RigMapperPoseAuthoringSessionIO.h"
#include "CrossRig/RigMapperPoseMappingService.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/WorldSettings.h"
#include "RigMapperAssetAccess.h"
#include "RigMapperEditorGraphUtils.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "Templates/UnrealTemplate.h"

namespace UE::RigMapper::PoseAuthoring::View
{
	static TArray<FString> CollectGraphFeatureNames(URigMapperDefinitionEditorGraph* InGraph)
	{
		TArray<FString> Names;
		if (InGraph == nullptr)
		{
			return Names;
		}
		for (UEdGraphNode* GraphNode : InGraph->Nodes)
		{
			if (const URigMapperDefinitionEditorGraphNode* Node = Cast<URigMapperDefinitionEditorGraphNode>(GraphNode))
			{
				if (!Node->NodeName.IsEmpty())
				{
					Names.Add(Node->NodeName);
				}
			}
		}
		return Names;
	}

	static FBox GetLocalFramingBounds(const UDebugSkelMeshComponent& InComponent)
	{
		if (const USkeletalMesh* Mesh = InComponent.GetSkeletalMeshAsset())
		{
			// Component bounds can cover an entire physics skeleton even when the displayed mesh is only one part.
			return Mesh->GetImportedBounds().GetBox();
		}
		return FBox(ForceInit);
	}

	static FBox GetWorldFramingBounds(const UDebugSkelMeshComponent& InComponent)
	{
		const FBox LocalBounds = GetLocalFramingBounds(InComponent);
		return LocalBounds.IsValid ? LocalBounds.TransformBy(InComponent.GetComponentTransform()) : FBox(ForceInit);
	}
}

namespace UE::RigMapper::PoseAuthoring::Guidance
{
	/** Compares values the way the runtime sees them: processor inputs are floats. */
	static bool IsAtValue(double InValue, double InReference)
	{
		return static_cast<float>(InValue) == static_cast<float>(InReference);
	}

	static double GetNeutral(const FRigMapperAuthoringSide& InSide, const FRigMapperAuthoringChannel& InChannel)
	{
		const FRigMapperPoseValue* Neutral = InSide.Neutral.FindValue(InChannel.Name);
		return Neutral ? Neutral->Value : InChannel.NeutralValue;
	}

	static bool IsPosed(const FRigMapperAuthoringSide& InSide)
	{
		return InSide.Channels.ContainsByPredicate([&InSide](const FRigMapperAuthoringChannel& InChannel)
		{
			return InChannel.bIncluded && !IsAtValue(InChannel.Value, GetNeutral(InSide, InChannel));
		});
	}

	static FString JoinNames(const TArray<FString>& InNames)
	{
		constexpr int32 MaxShown = 3;
		TArray<FString> Shown;
		for (int32 Index = 0; Index < InNames.Num() && Index < MaxShown; ++Index)
		{
			Shown.Add(TEXT("'") + InNames[Index] + TEXT("'"));
		}
		FString Result = FString::Join(Shown, TEXT(", "));
		if (InNames.Num() > MaxShown)
		{
			Result += FString::Printf(TEXT(" and %d more"), InNames.Num() - MaxShown);
		}
		return Result;
	}

	static bool DiffersFromRest(const FRigMapperAuthoringSide& InSide, const FRigMapperPoseSnapshot& InRest)
	{
		for (const FRigMapperPoseValue& Value : InSide.Neutral.Values)
		{
			const FRigMapperPoseValue* Rest = InRest.FindValue(Value.Name);
			if (!Rest || !IsAtValue(Value.Value, Rest->Value))
			{
				return true;
			}
		}
		return false;
	}
}

FRigMapperPoseAuthoringScene::FRigMapperPoseAuthoringScene()
	: FAdvancedPreviewScene(FPreviewScene::ConstructionValues()
		.AllowAudioPlayback(false)
		.ShouldSimulatePhysics(false)
		.SetTransactional(false))
{
	GetWorld()->GetWorldSettings()->bEnableWorldBoundsChecks = false;
}

void FRigMapperPoseAuthoringScene::Tick(float InDeltaTime)
{
	if (bActive)
	{
		FAdvancedPreviewScene::Tick(InDeltaTime);
		GetWorld()->Tick(LEVELTICK_All, InDeltaTime);
	}
}

void FRigMapperPoseAuthoringScene::SetActive(bool bInActive)
{
	bActive = bInActive;
}

uint64 FRigMapperPoseAuthoringViewModel::MakeSessionRevisionBase()
{
	// Each session counts within its own 2^32 block. Scripts carry revisions as JSON numbers, doubles, which hold
	// integers exactly up to 2^53, leaving 2^21 sessions per editor run.
	static std::atomic<uint64> SessionCount = 0;
	return (++SessionCount) << 32;
}

FRigMapperPoseAuthoringViewModel::FRigMapperPoseAuthoringViewModel(URigMapperDefinitionEditorGraph* InGraph)
	: Graph(InGraph)
	, Scene(MakeShared<FRigMapperPoseAuthoringScene>())
{
	if (InGraph && InGraph->GetDefinition())
	{
		URigMapperDefinition* Definition = InGraph->GetDefinition();
		Session.DefinitionPath = Definition->GetPathName();
		MeshSelectionDefinition = Definition;
		PreviewMeshesChangedHandle = Definition->OnPreviewMeshesChanged.AddRaw(this, &FRigMapperPoseAuthoringViewModel::AdoptSharedMeshes);
		AdoptSharedMeshes();
	}
	Status = TEXT("Choose source and target rigs.");
}

FRigMapperPoseAuthoringViewModel::~FRigMapperPoseAuthoringViewModel()
{
	Shutdown();
}

const FRigMapperPoseAuthoringSession& FRigMapperPoseAuthoringViewModel::GetSession() const
{
	return Session;
}

const FRigMapperAuthoringSide& FRigMapperPoseAuthoringViewModel::GetSide(bool bSource) const
{
	return bSource ? Session.Source : Session.Target;
}

void FRigMapperPoseAuthoringViewModel::RebuildChannelIndex() const
{
	SourceChannelIndex.Reset();
	TargetChannelIndex.Reset();
	SourceChannelIndex.Reserve(Session.Source.Channels.Num());
	TargetChannelIndex.Reserve(Session.Target.Channels.Num());
	for (int32 Index = 0; Index < Session.Source.Channels.Num(); ++Index)
	{
		SourceChannelIndex.Add(Session.Source.Channels[Index].Name, Index);
	}
	for (int32 Index = 0; Index < Session.Target.Channels.Num(); ++Index)
	{
		TargetChannelIndex.Add(Session.Target.Channels[Index].Name, Index);
	}
	bChannelIndexValid = true;
}

void FRigMapperPoseAuthoringViewModel::InvalidateChannelIndex()
{
	bChannelIndexValid = false;
	++ChannelRevision;
}

uint32 FRigMapperPoseAuthoringViewModel::GetChannelRevision() const
{
	return ChannelRevision;
}

uint64 FRigMapperPoseAuthoringViewModel::GetRevision() const
{
	return Revision;
}

uint64 FRigMapperPoseAuthoringViewModel::GetConfigurationRevision() const
{
	return ConfigurationRevision;
}

uint64 FRigMapperPoseAuthoringViewModel::GetSideRevision(bool bSource) const
{
	return bSource ? SourceSideRevision : TargetSideRevision;
}

const FRigMapperAuthoringRigSettings& FRigMapperPoseAuthoringViewModel::GetDraft(bool bSource) const
{
	return bSource ? DraftSource : DraftTarget;
}

FRigMapperAuthoringRigSettings& FRigMapperPoseAuthoringViewModel::GetDraftMutable(bool bSource)
{
	return bSource ? DraftSource : DraftTarget;
}

uint64 FRigMapperPoseAuthoringViewModel::GetDraftRevision() const
{
	return DraftRevision;
}

void FRigMapperPoseAuthoringViewModel::MarkDraftEdited()
{
	// Drafts are session state readers poll under the revision, but they are not unsaved authoring
	// work: a mesh pick before Start Posing must not make the session dirty.
	++DraftRevision;
	++Revision;
	bDraftSetupErrorValid = false;
}

void FRigMapperPoseAuthoringViewModel::AdoptDraftsFromSession()
{
	DraftSource = Session.Source.Settings;
	DraftTarget = Session.Target.Settings;
	// Frozen is session state, not setup: an adopted frozen session must not make the next Start
	// Posing begin frozen (every channel editable) without the user choosing Freeze and Edit.
	DraftSource.bFrozenFrame = false;
	DraftTarget.bFrozenFrame = false;
	MarkDraftEdited();
	PublishSharedMeshes();
}

void FRigMapperPoseAuthoringViewModel::ReplaceDraftMesh(bool bSource, const FSoftObjectPath& InMesh)
{
	FRigMapperAuthoringRigSettings& Settings = GetDraftMutable(bSource);
	const FSoftObjectPath PreviousMesh = Settings.Mesh;
	Settings.Mesh = InMesh;
	UE::RigMapper::AssetAccess::LoadVisibleAsset(Settings.Mesh);
	// Deformation overrides belong to the previous mesh. Discover the new mesh's defaults,
	// including an empty post-process field when it has no attached AnimBlueprint.
	Settings.PostProcessAnimBlueprint.Reset();
	Settings.PoseAsset.Reset();
	UE::RigMapper::PoseAuthoring::RefreshInheritedAssets(Settings, PreviousMesh);
}

void FRigMapperPoseAuthoringViewModel::AdoptSharedMeshes()
{
	URigMapperDefinition* Definition = MeshSelectionDefinition.Get();
	if (!Definition || bClosed || bPublishingMeshSelection)
	{
		return;
	}
	bool bChanged = false;
	for (const bool bSource : { true, false })
	{
		const FSoftObjectPath Mesh = (bSource ? Definition->SourceSkeletalMesh : Definition->TargetSkeletalMesh).ToSoftObjectPath();
		if (GetDraft(bSource).Mesh != Mesh)
		{
			ReplaceDraftMesh(bSource, Mesh);
			bChanged = true;
		}
	}
	if (bChanged)
	{
		// A selection change must not discard a configured rig or its recorded examples.
		MarkDraftEdited();
	}
}

void FRigMapperPoseAuthoringViewModel::PublishSharedMeshes()
{
	if (URigMapperDefinition* Definition = MeshSelectionDefinition.Get())
	{
		TGuardValue<bool> PublishingGuard(bPublishingMeshSelection, true);
		UE::RigMapper::EditorGraph::SetPreviewMeshes(Definition, DraftSource.Mesh, DraftTarget.Mesh);
	}
}

bool FRigMapperPoseAuthoringViewModel::SetDraftMesh(bool bSource, const FSoftObjectPath& InMesh)
{
	if (bClosed)
	{
		return SetError(TEXT("The Pose Pairs session is closed."));
	}
	if (GetDraft(bSource).Mesh == InMesh)
	{
		return true;
	}
	// Refused before the draft changes: a mesh the definition will not hold would otherwise stay in the draft, which
	// would then differ from the definition and fail every later publish.
	FString RefusalReason;
	const URigMapperDefinition* Definition = MeshSelectionDefinition.Get();
	const bool bAllowed = Definition
		? UE::RigMapper::EditorGraph::CanSetPreviewMeshes(*Definition, bSource ? InMesh : DraftSource.Mesh, bSource ? DraftTarget.Mesh : InMesh, RefusalReason)
		: UE::RigMapper::AssetAccess::CanReferenceAsset(nullptr, InMesh, RefusalReason);
	if (!bAllowed)
	{
		return SetError(RefusalReason);
	}
	ReplaceDraftMesh(bSource, InMesh);
	MarkDraftEdited();
	PublishSharedMeshes();
	return true;
}

void FRigMapperPoseAuthoringViewModel::SetDraftProvider(bool bSource, ERigMapperAuthoringProvider InProvider)
{
	FRigMapperAuthoringRigSettings& Settings = GetDraftMutable(bSource);
	Settings.Provider = InProvider;
	Settings.bFrozenFrame = false;
	if (Settings.Provider != ERigMapperAuthoringProvider::ControlCurves)
	{
		Settings.ControlRig.Reset();
	}
	else if (Settings.ControlRig.IsNull())
	{
		// Restore only the mesh default Control Rig; PoseAsset/post-process choices stay untouched.
		Settings.ControlRig = UE::RigMapper::PoseAuthoring::DiscoverMeshDefaults(Settings.Mesh).ControlRig;
	}
	if (Settings.Provider != ERigMapperAuthoringProvider::AnimationFrame)
	{
		Settings.Animation.Reset();
		Settings.TimeSeconds = 0.0;
	}
	MarkDraftEdited();
}

void FRigMapperPoseAuthoringViewModel::SetDraftControlRig(bool bSource, const FSoftObjectPath& InAsset)
{
	GetDraftMutable(bSource).ControlRig = InAsset;
	MarkDraftEdited();
}

void FRigMapperPoseAuthoringViewModel::SetDraftPostProcessAnimBlueprint(bool bSource, const FSoftObjectPath& InAsset)
{
	GetDraftMutable(bSource).PostProcessAnimBlueprint = InAsset;
	MarkDraftEdited();
}

void FRigMapperPoseAuthoringViewModel::SetDraftPoseAsset(bool bSource, const FSoftObjectPath& InAsset)
{
	GetDraftMutable(bSource).PoseAsset = InAsset;
	MarkDraftEdited();
}

void FRigMapperPoseAuthoringViewModel::SetDraftAnimation(bool bSource, const FSoftObjectPath& InAsset, double InTimeSeconds)
{
	FRigMapperAuthoringRigSettings& Settings = GetDraftMutable(bSource);
	Settings.Animation = InAsset;
	Settings.TimeSeconds = FMath::IsFinite(InTimeSeconds) ? InTimeSeconds : 0.0;
	MarkDraftEdited();
}

FString FRigMapperPoseAuthoringViewModel::GetDraftSetupError() const
{
	if (!bDraftSetupErrorValid)
	{
		// Discovery resolves only; the drafts may reference meshes not yet loaded (e.g. a loaded
		// session). One load per recompute, not per Slate poll.
		const bool bSourceMeshLoaded = UE::RigMapper::AssetAccess::LoadVisibleAsset<USkeletalMesh>(DraftSource.Mesh) != nullptr;
		const bool bTargetMeshLoaded = UE::RigMapper::AssetAccess::LoadVisibleAsset<USkeletalMesh>(DraftTarget.Mesh) != nullptr;
		FString SourceError;
		FString TargetError;
		UE::RigMapper::PoseAuthoring::PreflightProvider(DraftSource, SourceError);
		UE::RigMapper::PoseAuthoring::PreflightProvider(DraftTarget, TargetError);
		// A mesh that does not load, or that the user cannot see, is reported here in the words the driver would use at
		// Start Posing, rather than passing preflight and failing there.
		static const TCHAR* MeshNotLoadedError = TEXT("Choose a skeletal mesh with a skeleton and at least one bone.");
		if (SourceError.IsEmpty() && !bSourceMeshLoaded)
		{
			SourceError = MeshNotLoadedError;
		}
		if (TargetError.IsEmpty() && !bTargetMeshLoaded)
		{
			TargetError = MeshNotLoadedError;
		}
		TArray<FString> Errors;
		if (!SourceError.IsEmpty())
		{
			Errors.Add(TEXT("Source: ") + SourceError);
		}
		if (!TargetError.IsEmpty())
		{
			Errors.Add(TEXT("Target: ") + TargetError);
		}
		CachedDraftSetupError = FString::Join(Errors, TEXT("\n"));
		bDraftSetupErrorValid = true;
	}
	return CachedDraftSetupError;
}

bool FRigMapperPoseAuthoringViewModel::ConfigureFromDrafts()
{
	const FString SetupError = GetDraftSetupError();
	if (!SetupError.IsEmpty())
	{
		return SetError(SetupError);
	}
	// Copies: Configure re-adopts the drafts from the configured sides on success.
	const FRigMapperAuthoringRigSettings Source = DraftSource;
	const FRigMapperAuthoringRigSettings Target = DraftTarget;
	return Configure(Source, Target);
}

const FRigMapperAuthoringChannel* FRigMapperPoseAuthoringViewModel::FindChannel(bool bSource, const FString& InName) const
{
	if (!bChannelIndexValid)
	{
		RebuildChannelIndex();
	}
	const TArray<FRigMapperAuthoringChannel>& Channels = GetSide(bSource).Channels;
	const FChannelIndexMap* Index = bSource ? &SourceChannelIndex : &TargetChannelIndex;
	const int32* ChannelIndex = Index->Find(InName);
	// Positions are only as fresh as the last InvalidateChannelIndex. A side replaced without it must
	// cost a rebuild, never an out-of-range read or a write to the wrong channel.
	// A miss also rebuilds: a same-length replacement list can hold a name the stale index lacks.
	// Capped at once per frame so rows still naming a removed channel cannot rebuild on every poll.
	const bool bStaleHit = ChannelIndex && (!Channels.IsValidIndex(*ChannelIndex)
		|| !Channels[*ChannelIndex].Name.Equals(InName, ESearchCase::CaseSensitive));
	const bool bRetryMiss = !ChannelIndex && LastMissRebuildFrame != GFrameCounter;
	if (bStaleHit || bRetryMiss)
	{
		LastMissRebuildFrame = GFrameCounter;
		RebuildChannelIndex();
		ChannelIndex = Index->Find(InName);
	}
	return ChannelIndex && Channels.IsValidIndex(*ChannelIndex) ? &Channels[*ChannelIndex] : nullptr;
}

FRigMapperAuthoringChannel* FRigMapperPoseAuthoringViewModel::FindChannelMutable(bool bSource, const FString& InName)
{
	return const_cast<FRigMapperAuthoringChannel*>(FindChannel(bSource, InName));
}

TSharedRef<FRigMapperPoseAuthoringScene> FRigMapperPoseAuthoringViewModel::GetScene() const
{
	return Scene.ToSharedRef();
}

FBox FRigMapperPoseAuthoringViewModel::GetPreviewBounds() const
{
	FBox Bounds(ForceInit);
	if (SourceDriver && SourceDriver->GetComponent())
	{
		Bounds += UE::RigMapper::PoseAuthoring::View::GetWorldFramingBounds(*SourceDriver->GetComponent());
	}
	if (TargetDriver && TargetDriver->GetComponent())
	{
		Bounds += UE::RigMapper::PoseAuthoring::View::GetWorldFramingBounds(*TargetDriver->GetComponent());
	}
	if (bShowingMapped && MappedDriver && MappedDriver->GetComponent())
	{
		Bounds += UE::RigMapper::PoseAuthoring::View::GetWorldFramingBounds(*MappedDriver->GetComponent());
	}
	return Bounds;
}

bool FRigMapperPoseAuthoringViewModel::IsConfigured() const
{
	return !bClosed && SourceDriver.IsValid() && TargetDriver.IsValid();
}

bool FRigMapperPoseAuthoringViewModel::IsDirty() const
{
	return bDirty;
}

bool FRigMapperPoseAuthoringViewModel::HasProposal() const
{
	return bHasProposal && !bClosed;
}

bool FRigMapperPoseAuthoringViewModel::CanCommitProposal() const
{
	return HasProposal() && bComparisonValid;
}

bool FRigMapperPoseAuthoringViewModel::IsShowingMapped() const
{
	return bShowingMapped;
}

const FString& FRigMapperPoseAuthoringViewModel::GetStatus() const
{
	return Status;
}

const FString& FRigMapperPoseAuthoringViewModel::GetSessionFilename() const
{
	return SessionFilename;
}

const FString& FRigMapperPoseAuthoringViewModel::GetProposalSummary() const
{
	return Proposal.Summary;
}

bool FRigMapperPoseAuthoringViewModel::SetError(const FString& InError)
{
	Status = InError;
	return false;
}

void FRigMapperPoseAuthoringViewModel::MarkEdited(bool bInvalidateProposal)
{
	++Revision;
	bDirty = true;
	bReadinessValid = false;
	bCustomNeutralValid = false;
	++ChannelRevision;
	if (bInvalidateProposal)
	{
		InvalidateProposal();
	}
}

void FRigMapperPoseAuthoringViewModel::MarkPoseValueEdited()
{
	++Revision;
	bDirty = true;
	// Readiness only reads live values while no examples exist (IsPosed). Once examples exist it
	// depends on recorded examples/neutral/rule, so slider ticks keep the cached proposal path.
	if (Session.Examples.IsEmpty())
	{
		bReadinessValid = false;
	}
}

void FRigMapperPoseAuthoringViewModel::InvalidateProposal()
{
	++Revision;
	bReadinessValid = false;
	const bool bHadMappedRig = MappedDriver.IsValid();
	bHasProposal = false;
	bShowingMapped = false;
	bComparisonValid = false;
	Proposal = FRigMapperPoseMappingProposal();
	MappedDriver.Reset();
	ProposalEvaluator.SetDefinition(nullptr);
	if (ProposalDefinition.IsValid())
	{
		ProposalDefinition->InvalidateCache();
	}
	ProposalDefinition.Reset();
	if (bHadMappedRig)
	{
		UpdatePlacement();
	}
}

bool FRigMapperPoseAuthoringViewModel::Configure(
	const FRigMapperAuthoringRigSettings& InSource, const FRigMapperAuthoringRigSettings& InTarget)
{
	if (bClosed)
	{
		return SetError(TEXT("This editor has closed."));
	}

	TUniquePtr<FRigMapperPoseAuthoringDriver> NewSource = MakeUnique<FRigMapperPoseAuthoringDriver>();
	TUniquePtr<FRigMapperPoseAuthoringDriver> NewTarget = MakeUnique<FRigMapperPoseAuthoringDriver>();
	FRigMapperAuthoringSide SourceSide;
	FRigMapperAuthoringSide TargetSide;
	FString Error;
	if (!NewSource->Initialize(*Scene, InSource, SourceSide, Error))
	{
		return SetError(TEXT("Source: ") + Error);
	}
	if (!NewTarget->Initialize(*Scene, InTarget, TargetSide, Error))
	{
		return SetError(TEXT("Target: ") + Error);
	}

	InvalidateProposal();
	SourceDriver = MoveTemp(NewSource);
	TargetDriver = MoveTemp(NewTarget);
	SourceRestNeutral = SourceSide.Neutral;
	TargetRestNeutral = TargetSide.Neutral;
	Session.Source = MoveTemp(SourceSide);
	Session.Target = MoveTemp(TargetSide);
	Session.Examples.Reset();
	Session.ExampleReplays.Reset();
	NormalizeRuleForBlendEligibility();
	Session.GroupId = FGuid::NewGuid();
	InvalidateChannelIndex();
	++ConfigurationRevision;
	++SourceSideRevision;
	++TargetSideRevision;
	AdoptDraftsFromSession();
	MarkEdited(false);
	UpdatePlacement();
	Status = TEXT("Rigs ready.");
	const FString SourceWarning = SourceDriver->GetSetupWarning();
	const FString TargetWarning = TargetDriver->GetSetupWarning();
	if (!SourceWarning.IsEmpty())
	{
		Status += TEXT(" Source: ") + SourceWarning;
	}
	if (!TargetWarning.IsEmpty())
	{
		Status += TEXT(" Target: ") + TargetWarning;
	}
	return true;
}

bool FRigMapperPoseAuthoringViewModel::SetChannelValue(bool bSource, const FString& InName, double InValue)
{
	return SetChannelValues(bSource, { TPair<FString, double>(InName, InValue) });
}

bool FRigMapperPoseAuthoringViewModel::SetChannelValues(bool bSource, const TArray<TPair<FString, double>>& InValues)
{
	if (!IsConfigured())
	{
		return SetError(TEXT("Configure both rigs before posing."));
	}
	if (InValues.IsEmpty())
	{
		return SetError(TEXT("No channel values were given."));
	}
	FRigMapperAuthoringSide& Side = bSource ? Session.Source : Session.Target;
	// Validate everything before touching the side, so a rejected batch leaves no partial pose.
	TArray<FRigMapperAuthoringChannel*> Targets;
	Targets.Reserve(InValues.Num());
	FRigMapperNameSet SeenNames;
	for (const TPair<FString, double>& Edit : InValues)
	{
		FRigMapperAuthoringChannel* Channel = FindChannelMutable(bSource, Edit.Key);
		if (!Channel)
		{
			return SetError(FString::Printf(TEXT("Channel '%s' does not exist on the %s rig."), *Edit.Key,
				bSource ? TEXT("source") : TEXT("target")));
		}
		if (!Channel->bEditable)
		{
			return SetError(FString::Printf(TEXT("Channel '%s' is read-only. Freeze an animation frame before editing its curves."),
				*Edit.Key));
		}
		if (!FMath::IsFinite(Edit.Value) || FMath::Abs(Edit.Value) > static_cast<double>(MAX_flt))
		{
			return SetError(FString::Printf(TEXT("Channel '%s' needs a finite value the rig's float channel can represent."),
				*Edit.Key));
		}
		bool bAlreadySeen = false;
		SeenNames.Add(Edit.Key, &bAlreadySeen);
		if (bAlreadySeen)
		{
			return SetError(FString::Printf(TEXT("Channel '%s' is listed more than once."), *Edit.Key));
		}
		Targets.Add(Channel);
	}
	// ApplyPose can rewrite channel values while clamping before it fails, so snapshot values
	// (cheap doubles, no string copies) and restore them all on failure.
	TArray<double> PreviousValues;
	PreviousValues.Reserve(Side.Channels.Num());
	for (const FRigMapperAuthoringChannel& Existing : Side.Channels)
	{
		PreviousValues.Add(Existing.Value);
	}
	for (int32 EditIndex = 0; EditIndex < InValues.Num(); ++EditIndex)
	{
		Targets[EditIndex]->Value = static_cast<double>(static_cast<float>(InValues[EditIndex].Value));
	}
	FString Error;
	FRigMapperPoseAuthoringDriver* Driver = bSource ? SourceDriver.Get() : TargetDriver.Get();
	if (!Driver->ApplyPose(Side, Error))
	{
		for (int32 Index = 0; Index < Side.Channels.Num(); ++Index)
		{
			Side.Channels[Index].Value = PreviousValues[Index];
		}
		return SetError(Error);
	}
	MarkPoseValueEdited();
	if (bShowingMapped)
	{
		// The live edit already committed; comparison rebuild is best-effort (same as ResetPose).
		RefreshMappedPose();
	}
	else
	{
		Status = TEXT("Pose updated.");
	}
	return true;
}

void FRigMapperPoseAuthoringViewModel::SetChannelIncluded(bool bSource, const FString& InName, bool bIncluded)
{
	if (FRigMapperAuthoringChannel* Channel = FindChannelMutable(bSource, InName))
	{
		if (Channel->bIncluded != bIncluded)
		{
			Channel->bIncluded = bIncluded;
			NormalizeRuleForBlendEligibility();
			MarkEdited(false);
		}
	}
}

bool FRigMapperPoseAuthoringViewModel::SetMixerWeight(const FString& InName, double InWeight)
{
	if (!FMath::IsFinite(InWeight))
	{
		return SetError(TEXT("Mixer weights must be finite."));
	}
	if (FRigMapperAuthoringChannel* Channel = FindChannelMutable(true, InName))
	{
		Channel->MixerWeight = InWeight;
		MarkEdited(true);
		return true;
	}
	return SetError(TEXT("The source channel no longer exists."));
}

bool FRigMapperPoseAuthoringViewModel::SetLabel(const FString& InLabel)
{
	// The session codec rejects empty names at save time; rejecting here keeps the failure next
	// to the field that caused it instead of surfacing later as an unexplained save error.
	const FString Trimmed = InLabel.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return SetError(TEXT("Mapping name must not be empty."));
	}
	if (!Session.Label.Equals(Trimmed, ESearchCase::CaseSensitive))
	{
		Session.Label = Trimmed;
		MarkEdited(true);
	}
	return true;
}

void FRigMapperPoseAuthoringViewModel::SetRule(ERigMapperAuthoringRule InRule)
{
	if (InRule == ERigMapperAuthoringRule::CombinedExpression && !CanUseManualBlendWeights())
	{
		SetError(TEXT("Manual blend weights require multiple source candidates for at least one target."));
		return;
	}
	if (Session.Rule != InRule)
	{
		Session.Rule = InRule;
		MarkEdited(true);
	}
}

bool FRigMapperPoseAuthoringViewModel::ResetPose(bool bSource, bool bIncludedOnly)
{
	if (!IsConfigured())
	{
		return false;
	}
	FRigMapperAuthoringSide& Side = bSource ? Session.Source : Session.Target;
	if (Side.Settings.Provider == ERigMapperAuthoringProvider::AnimationFrame && !Side.Settings.bFrozenFrame)
	{
		return SetError(TEXT("Freeze the animation frame before resetting individual curves."));
	}
	TArray<double> PreviousValues;
	PreviousValues.Reserve(Side.Channels.Num());
	for (FRigMapperAuthoringChannel& Channel : Side.Channels)
	{
		PreviousValues.Add(Channel.Value);
		if (!bIncludedOnly || Channel.bIncluded)
		{
			Channel.Value = Channel.NeutralValue;
		}
	}
	FString Error;
	if (!(bSource ? SourceDriver : TargetDriver)->ApplyPose(Side, Error))
	{
		for (int32 Index = 0; Index < Side.Channels.Num(); ++Index)
		{
			Side.Channels[Index].Value = PreviousValues[Index];
		}
		return SetError(Error);
	}
	MarkPoseValueEdited();
	if (bShowingMapped)
	{
		RefreshMappedPose();
	}
	return true;
}

FRigMapperPoseSnapshot FRigMapperPoseAuthoringViewModel::MakeSnapshot(const FRigMapperAuthoringSide& InSide, bool bIncludedOnly)
{
	FRigMapperPoseSnapshot Snapshot;
	Snapshot.Provider = InSide.Settings.Provider == ERigMapperAuthoringProvider::ControlCurves
		? ERigMapperPoseCaptureProvider::ControlRigControls : ERigMapperPoseCaptureProvider::Curves;
	if (InSide.Settings.Provider == ERigMapperAuthoringProvider::AnimationFrame)
	{
		Snapshot.Provider = ERigMapperPoseCaptureProvider::AnimFrame;
	}
	Snapshot.CapturedAtUtc = FDateTime::UtcNow();
	for (const FRigMapperAuthoringChannel& Channel : InSide.Channels)
	{
		if (!bIncludedOnly || Channel.bIncluded)
		{
			Snapshot.SetValue(Channel.Name, Channel.Value);
		}
	}
	return Snapshot;
}

bool FRigMapperPoseAuthoringViewModel::SetCurrentPoseAsNeutral()
{
	if (!IsConfigured() || !Session.Examples.IsEmpty())
	{
		return SetError(TEXT("Set neutral before adding examples, or start a new mapping group first."));
	}
	for (FRigMapperAuthoringSide* Side : { &Session.Source, &Session.Target })
	{
		Side->Neutral = MakeSnapshot(*Side, false);
		for (FRigMapperAuthoringChannel& Channel : Side->Channels)
		{
			Channel.NeutralValue = Channel.Value;
		}
	}
	MarkEdited(true);
	Status = TEXT("Neutral set from current poses.");
	return true;
}

bool FRigMapperPoseAuthoringViewModel::RevertNeutralToRest()
{
	if (!IsConfigured() || !Session.Examples.IsEmpty())
	{
		return SetError(TEXT("The neutral is locked while examples exist. Remove them or start a New Group first."));
	}
	const FRigMapperPoseSnapshot* Rests[] = { &SourceRestNeutral, &TargetRestNeutral };
	FRigMapperAuthoringSide* Sides[] = { &Session.Source, &Session.Target };
	for (int32 SideIndex = 0; SideIndex < 2; ++SideIndex)
	{
		Sides[SideIndex]->Neutral = *Rests[SideIndex];
		for (FRigMapperAuthoringChannel& Channel : Sides[SideIndex]->Channels)
		{
			if (const FRigMapperPoseValue* Rest = Rests[SideIndex]->FindValue(Channel.Name))
			{
				Channel.NeutralValue = Rest->Value;
			}
		}
	}
	MarkEdited(true);
	Status = TEXT("Neutral reset to rest poses.");
	return true;
}

bool FRigMapperPoseAuthoringViewModel::CanUseManualBlendWeights() const
{
	if (IsConfigured())
	{
		int32 SelectedSourceCount = 0;
		int32 SelectedTargetCount = 0;
		for (const FRigMapperAuthoringChannel& Channel : Session.Source.Channels)
		{
			SelectedSourceCount += Channel.bIncluded ? 1 : 0;
		}
		for (const FRigMapperAuthoringChannel& Channel : Session.Target.Channels)
		{
			SelectedTargetCount += Channel.bIncluded ? 1 : 0;
		}
		if (SelectedSourceCount > 1 && SelectedTargetCount > 0)
		{
			return true;
		}
	}

	// Channel names are case-sensitive; stock FString keys would merge case-only variants (FRigMapperNameKeyFuncs).
	struct FTargetNameKeyFuncs : TDefaultMapKeyFuncs<FString, FRigMapperNameSet, false>
	{
		static bool Matches(const FString& InA, const FString& InB)
		{
			return FRigMapperNameKeyFuncs::Matches(InA, InB);
		}

		static uint32 GetKeyHash(const FString& InKey)
		{
			return FRigMapperNameKeyFuncs::GetKeyHash(InKey);
		}
	};
	TMap<FString, FRigMapperNameSet, FDefaultSetAllocator, FTargetNameKeyFuncs> SourcesByTarget;
	for (const FRigMapperPosePair& Example : Session.Examples)
	{
		for (const FRigMapperPoseValue& Target : Example.TargetReference.Values)
		{
			FRigMapperNameSet& Sources = SourcesByTarget.FindOrAdd(Target.Name);
			for (const FRigMapperPoseValue& Source : Example.Source.Values)
			{
				Sources.Add(Source.Name);
			}
			if (Sources.Num() > 1)
			{
				return true;
			}
		}
	}
	return false;
}

bool FRigMapperPoseAuthoringViewModel::HasCustomNeutral() const
{
	using namespace UE::RigMapper::PoseAuthoring::Guidance;
	if (bCustomNeutralValid)
	{
		return bCachedCustomNeutral;
	}
	bCustomNeutralValid = true;
	bCachedCustomNeutral = IsConfigured()
		&& (DiffersFromRest(Session.Source, SourceRestNeutral) || DiffersFromRest(Session.Target, TargetRestNeutral));
	return bCachedCustomNeutral;
}

void FRigMapperPoseAuthoringViewModel::ExcludeChannels(bool bSource, const TArray<FString>& InNames)
{
	FRigMapperAuthoringSide& Side = bSource ? Session.Source : Session.Target;
	int32 ExcludedCount = 0;
	for (FRigMapperAuthoringChannel& Channel : Side.Channels)
	{
		if (Channel.bIncluded && InNames.ContainsByPredicate([&Channel](const FString& Name)
			{
				return Name.Equals(Channel.Name, ESearchCase::CaseSensitive);
			}))
		{
			Channel.bIncluded = false;
			++ExcludedCount;
		}
	}
	if (ExcludedCount > 0)
	{
		NormalizeRuleForBlendEligibility();
		MarkEdited(false);
		Status = FString::Printf(TEXT("Deselected %d %s channel(s)."),
			ExcludedCount, bSource ? TEXT("source") : TEXT("target"));
	}
}

const FRigMapperPoseAuthoringViewModel::FReadiness& FRigMapperPoseAuthoringViewModel::GetReadiness() const
{
	using namespace UE::RigMapper::PoseAuthoring::Guidance;
	if (bReadinessValid)
	{
		return CachedReadiness;
	}
	bReadinessValid = true;
	FReadiness& Result = CachedReadiness;
	Result = FReadiness();
	if (!IsConfigured())
	{
		Result.Message = TEXT("Choose source and target rigs.");
		return Result;
	}

	if (!Session.Examples.IsEmpty())
	{
		FRigMapperPoseMappingProposal Candidate;
		FString Error;
		Result.Step = 3;
		if (!FRigMapperPoseMappingService::BuildProposal(Session, Candidate, Error,
			UE::RigMapper::PoseAuthoring::View::CollectGraphFeatureNames(Graph.Get())))
		{
			Result.Message = TEXT("Can't build mapping: ") + Error;
			return Result;
		}
		Result.bReady = true;
		Result.Step = 4;
		Result.Message = FString::Printf(TEXT("Ready: %d -> %d channel(s), %d example(s)."),
			Candidate.Inputs.Num(), Candidate.Outputs.Num(), Session.Examples.Num());
		return Result;
	}

	int32 SourceCount = 0;
	int32 TargetCount = 0;
	for (const FRigMapperAuthoringChannel& Channel : Session.Source.Channels)
	{
		SourceCount += Channel.bIncluded ? 1 : 0;
	}
	for (const FRigMapperAuthoringChannel& Channel : Session.Target.Channels)
	{
		TargetCount += Channel.bIncluded ? 1 : 0;
	}
	if (SourceCount == 0 || TargetCount == 0)
	{
		Result.Step = 1;
		Result.Message = FString::Printf(TEXT("Select %s channels."),
			SourceCount == 0 && TargetCount == 0 ? TEXT("source and target") : SourceCount == 0 ? TEXT("source") : TEXT("target"));
		return Result;
	}

	const bool bSourcePosed = IsPosed(Session.Source);
	const bool bTargetPosed = IsPosed(Session.Target);
	Result.Step = bSourcePosed && bTargetPosed ? 3 : 2;
	Result.Message = Result.Step == 2
		? FString::Printf(TEXT("Pose %s."),
			!bSourcePosed && !bTargetPosed ? TEXT("both rigs") : !bSourcePosed ? TEXT("source rig") : TEXT("target rig"))
		: FString(TEXT("Add Example."));
	return Result;
}

bool FRigMapperPoseAuthoringViewModel::SampleAnimation(bool bSource, double InTimeSeconds)
{
	if (!IsConfigured() || !FMath::IsFinite(InTimeSeconds))
	{
		return SetError(TEXT("Choose an animation and a finite frame time first."));
	}
	FRigMapperAuthoringSide NewSide = GetSide(bSource);
	NewSide.Settings.bFrozenFrame = false;
	FString Error;
	if (!(bSource ? SourceDriver : TargetDriver)->SampleAnimation(InTimeSeconds, NewSide, Error))
	{
		return SetError(Error);
	}
	// The driver clamps to the animation's length, so report the time it sampled, not the one asked for.
	const double SampledTimeSeconds = NewSide.Settings.TimeSeconds;
	(bSource ? Session.Source : Session.Target) = MoveTemp(NewSide);
	InvalidateChannelIndex();
	++(bSource ? SourceSideRevision : TargetSideRevision);
	MarkEdited(false);
	// Set before the mapped refresh so a comparison message from it takes precedence.
	Status = FString::Printf(TEXT("Sampled %s frame at %.3f s."),
		bSource ? TEXT("source") : TEXT("target"), SampledTimeSeconds);
	if (bShowingMapped)
	{
		if (!bSource)
		{
			MappedDriver.Reset();
			CompareProposal(true);
		}
		else
		{
			RefreshMappedPose();
		}
	}
	return true;
}

bool FRigMapperPoseAuthoringViewModel::FreezeAnimation(bool bSource)
{
	FRigMapperAuthoringSide& Side = bSource ? Session.Source : Session.Target;
	if (!IsConfigured() || Side.Settings.Provider != ERigMapperAuthoringProvider::AnimationFrame)
	{
		return SetError(TEXT("Only an animation-frame provider can be frozen."));
	}
	Side.Settings.bFrozenFrame = true;
	for (FRigMapperAuthoringChannel& Channel : Side.Channels)
	{
		Channel.bEditable = true;
	}
	MarkEdited(false);
	Status = TEXT("Frame frozen.");
	return true;
}

void FRigMapperPoseAuthoringViewModel::NormalizeRuleForBlendEligibility()
{
	if (Session.Rule == ERigMapperAuthoringRule::CombinedExpression && !CanUseManualBlendWeights())
	{
		Session.Rule = ERigMapperAuthoringRule::Independent;
		InvalidateProposal();
	}
}

void FRigMapperPoseAuthoringViewModel::ClearExampleSelection()
{
	for (FRigMapperAuthoringSide* Side : { &Session.Source, &Session.Target })
	{
		for (FRigMapperAuthoringChannel& Channel : Side->Channels)
		{
			Channel.bIncluded = false;
		}
	}
	NormalizeRuleForBlendEligibility();
}

bool FRigMapperPoseAuthoringViewModel::StartNewExample()
{
	if (!IsConfigured())
	{
		return SetError(TEXT("Configure both rigs before starting an example."));
	}
	ClearExampleSelection();
	MarkEdited(false);
	Status = TEXT("New example: select channels.");
	return true;
}

bool FRigMapperPoseAuthoringViewModel::AddExample(const FString& InLabel)
{
	FString Label = InLabel.TrimStartAndEnd();
	if (!IsConfigured())
	{
		return SetError(TEXT("Configure and pose both rigs before adding an example."));
	}
	if (Label.IsEmpty())
	{
		int32 ExampleNumber = 1;
		do
		{
			Label = FString::Printf(TEXT("Example %d"), ExampleNumber++);
		}
		while (Session.Examples.ContainsByPredicate([&Label](const FRigMapperPosePair& InPair)
		{
			return InPair.Label.Equals(Label, ESearchCase::CaseSensitive);
		}));
	}
	if (Session.Examples.ContainsByPredicate([&Label](const FRigMapperPosePair& InPair)
	{
		return InPair.Label.Equals(Label, ESearchCase::CaseSensitive);
	}))
	{
		return SetError(TEXT("An example already has that label. Rename it or remove the previous example."));
	}
	FRigMapperPosePair Pair;
	Pair.Label = Label;
	Pair.Source = MakeSnapshot(Session.Source, true);
	Pair.TargetReference = MakeSnapshot(Session.Target, true);
	Pair.CapturedAtUtc = FDateTime::UtcNow();
	if (!Pair.IsValid())
	{
		return SetError(TEXT("Select at least one source and one target channel before adding an example."));
	}
	FRigMapperAuthoringExampleReplay Replay;
	Replay.Label = Pair.Label;
	Replay.SourceSettings = Session.Source.Settings;
	Replay.TargetSettings = Session.Target.Settings;
	Replay.SourcePose = MakeSnapshot(Session.Source, false);
	Replay.TargetPose = MakeSnapshot(Session.Target, false);
	using namespace UE::RigMapper::PoseAuthoring::Guidance;
	TArray<FString> AtNeutral;
	for (const FRigMapperAuthoringChannel& Channel : Session.Source.Channels)
	{
		if (Channel.bIncluded && IsAtValue(Channel.Value, GetNeutral(Session.Source, Channel)))
		{
			AtNeutral.Add(Channel.Name);
		}
	}
	Session.Examples.Add(MoveTemp(Pair));
	Session.ExampleReplays.Add(MoveTemp(Replay));
	ClearExampleSelection();
	MarkEdited(true);
	Status = FString::Printf(TEXT("Added '%s'."), *Label);
	if (!AtNeutral.IsEmpty())
	{
		Status += FString::Printf(TEXT(" At neutral: %s."), *JoinNames(AtNeutral));
	}
	return true;
}

bool FRigMapperPoseAuthoringViewModel::UpdateExample(int32 InIndex)
{
	if (!IsConfigured() || !Session.Examples.IsValidIndex(InIndex))
	{
		return SetError(TEXT("Configure both rigs and choose an existing example to update."));
	}

	const FString Label = Session.Examples[InIndex].Label;
	FRigMapperPosePair UpdatedPair;
	UpdatedPair.Label = Label;
	UpdatedPair.Source = MakeSnapshot(Session.Source, true);
	UpdatedPair.TargetReference = MakeSnapshot(Session.Target, true);
	UpdatedPair.CapturedAtUtc = FDateTime::UtcNow();
	if (!UpdatedPair.IsValid())
	{
		return SetError(TEXT("Select at least one source and one target channel before updating an example."));
	}

	FRigMapperAuthoringExampleReplay UpdatedReplay;
	UpdatedReplay.Label = Label;
	UpdatedReplay.SourceSettings = Session.Source.Settings;
	UpdatedReplay.TargetSettings = Session.Target.Settings;
	UpdatedReplay.SourcePose = MakeSnapshot(Session.Source, false);
	UpdatedReplay.TargetPose = MakeSnapshot(Session.Target, false);
	const FRigMapperPoseSnapshot* FullSnapshots[] = { &UpdatedReplay.SourcePose, &UpdatedReplay.TargetPose };
	for (const FRigMapperPoseSnapshot* Snapshot : FullSnapshots)
	{
		if (Snapshot->IsEmpty())
		{
			return SetError(TEXT("Both complete replay poses must contain channel values before updating an example."));
		}
		TSet<FString> Names;
		for (const FRigMapperPoseValue& Value : Snapshot->Values)
		{
			if (Value.Name.IsEmpty() || !FMath::IsFinite(Value.Value) || Names.Contains(Value.Name))
			{
				return SetError(TEXT("A complete replay pose contains an empty/duplicate channel name or non-finite value."));
			}
			Names.Add(Value.Name);
		}
	}
	if (!FMath::IsFinite(UpdatedReplay.SourceSettings.TimeSeconds) || UpdatedReplay.SourceSettings.TimeSeconds < 0.0
		|| !FMath::IsFinite(UpdatedReplay.TargetSettings.TimeSeconds) || UpdatedReplay.TargetSettings.TimeSeconds < 0.0)
	{
		return SetError(TEXT("Replay frame times must be finite and non-negative."));
	}

	const int32 ReplayIndex = Session.ExampleReplays.IndexOfByPredicate([&Label](const FRigMapperAuthoringExampleReplay& InReplay)
	{
		return InReplay.Label.Equals(Label, ESearchCase::CaseSensitive);
	});

	// Construct and validate the complete replacement before changing either persisted collection.
	Session.Examples[InIndex] = MoveTemp(UpdatedPair);
	if (ReplayIndex != INDEX_NONE)
	{
		Session.ExampleReplays[ReplayIndex] = MoveTemp(UpdatedReplay);
	}
	else
	{
		Session.ExampleReplays.Add(MoveTemp(UpdatedReplay));
	}
	NormalizeRuleForBlendEligibility();
	MarkEdited(true);
	Status = FString::Printf(TEXT("Updated '%s'."), *Label);
	return true;
}

bool FRigMapperPoseAuthoringViewModel::RenameExample(int32 InIndex, const FString& InNewLabel)
{
	if (!Session.Examples.IsValidIndex(InIndex))
	{
		return SetError(TEXT("Choose an existing example to rename."));
	}
	const FString NewLabel = InNewLabel.TrimStartAndEnd();
	if (NewLabel.IsEmpty())
	{
		return SetError(TEXT("Example label must not be empty."));
	}
	for (int32 Index = 0; Index < Session.Examples.Num(); ++Index)
	{
		if (Index != InIndex && Session.Examples[Index].Label.Equals(NewLabel, ESearchCase::CaseSensitive))
		{
			return SetError(TEXT("An example already has that label."));
		}
	}

	const FString OldLabel = Session.Examples[InIndex].Label;
	if (OldLabel.Equals(NewLabel, ESearchCase::CaseSensitive))
	{
		return true;
	}
	const int32 ReplayIndex = Session.ExampleReplays.IndexOfByPredicate([&OldLabel](const FRigMapperAuthoringExampleReplay& InReplay)
	{
		return InReplay.Label.Equals(OldLabel, ESearchCase::CaseSensitive);
	});
	Session.Examples[InIndex].Label = NewLabel;
	if (ReplayIndex != INDEX_NONE)
	{
		Session.ExampleReplays[ReplayIndex].Label = NewLabel;
	}
	MarkEdited(true);
	Status = FString::Printf(TEXT("Renamed '%s' to '%s'."), *OldLabel, *NewLabel);
	return true;
}

bool FRigMapperPoseAuthoringViewModel::RestoreExample(int32 InIndex)
{
	if (!IsConfigured() || !Session.Examples.IsValidIndex(InIndex))
	{
		return SetError(TEXT("Configure both rigs and choose an existing example to recall."));
	}
	const FRigMapperPosePair& Example = Session.Examples[InIndex];
	const FString Label = Example.Label;
	const FRigMapperAuthoringExampleReplay* Replay = Session.ExampleReplays.FindByPredicate(
		[&Label](const FRigMapperAuthoringExampleReplay& InReplay)
		{
			return InReplay.Label.Equals(Label, ESearchCase::CaseSensitive);
		});
	if (!Replay)
	{
		return SetError(TEXT("This example contains fitting values but no complete replay pose. It cannot be recalled exactly."));
	}

	// Reinitialize both rigs at the recorded settings first: the inventory to check the replay against
	// is the one the rig exposes at the recorded frame, not whatever the current frame exposes.
	FRigMapperAuthoringRigSettings Settings[] = { Replay->SourceSettings, Replay->TargetSettings };
	const FRigMapperPoseSnapshot* Snapshots[] = { &Replay->SourcePose, &Replay->TargetPose };
	const FRigMapperPoseSnapshot* Selections[] = { &Example.Source, &Example.TargetReference };
	const FRigMapperAuthoringSide* Current[] = { &Session.Source, &Session.Target };
	TUniquePtr<FRigMapperPoseAuthoringDriver> Drivers[] = {
		MakeUnique<FRigMapperPoseAuthoringDriver>(), MakeUnique<FRigMapperPoseAuthoringDriver>()
	};
	FRigMapperAuthoringSide Sides[2];
	FRigMapperPoseSnapshot Rests[2];
	FString Error;
	for (int32 SideIndex = 0; SideIndex < 2; ++SideIndex)
	{
		if (Settings[SideIndex].Provider == ERigMapperAuthoringProvider::AnimationFrame)
		{
			Settings[SideIndex].bFrozenFrame = true;
		}
		if (!Drivers[SideIndex]->Initialize(*Scene, Settings[SideIndex], Sides[SideIndex], Error))
		{
			return SetError(Error);
		}
		Rests[SideIndex] = Sides[SideIndex].Neutral;
		FRigMapperAuthoringSide& Side = Sides[SideIndex];
		// Hashed, case-sensitive lookups: rigs carry thousands of channels and recall runs on the game thread.
		FChannelIndexMap CurrentIndex;
		FChannelIndexMap NewIndex;
		FChannelIndexMap RecordedIndex;
		FChannelIndexMap SelectedIndex;
		SelectedIndex.Reserve(Selections[SideIndex]->Values.Num());
		for (int32 Index = 0; Index < Selections[SideIndex]->Values.Num(); ++Index)
		{
			SelectedIndex.Add(Selections[SideIndex]->Values[Index].Name, Index);
		}
		CurrentIndex.Reserve(Current[SideIndex]->Channels.Num());
		NewIndex.Reserve(Side.Channels.Num());
		RecordedIndex.Reserve(Snapshots[SideIndex]->Values.Num());
		for (int32 Index = 0; Index < Current[SideIndex]->Channels.Num(); ++Index)
		{
			CurrentIndex.Add(Current[SideIndex]->Channels[Index].Name, Index);
		}
		for (int32 Index = 0; Index < Side.Channels.Num(); ++Index)
		{
			NewIndex.Add(Side.Channels[Index].Name, Index);
		}
		for (int32 Index = 0; Index < Snapshots[SideIndex]->Values.Num(); ++Index)
		{
			RecordedIndex.Add(Snapshots[SideIndex]->Values[Index].Name, Index);
		}
		// Full replay preserves deformation from unselected controls; only the sparse evidence
		// determines which channels this example selected. Neutral and mix weights remain group settings.
		for (FRigMapperAuthoringChannel& Channel : Side.Channels)
		{
			if (const int32* ExistingIndex = CurrentIndex.Find(Channel.Name))
			{
				const FRigMapperAuthoringChannel& Existing = Current[SideIndex]->Channels[*ExistingIndex];
				Channel.NeutralValue = Existing.NeutralValue;
				Channel.MixerWeight = Existing.MixerWeight;
			}
			Channel.bIncluded = SelectedIndex.Contains(Channel.Name);
			if (const int32* RecordedValueIndex = RecordedIndex.Find(Channel.Name))
			{
				const double Recorded = Snapshots[SideIndex]->Values[*RecordedValueIndex].Value;
				if (!FMath::IsFinite(Recorded) || FMath::Abs(Recorded) > static_cast<double>(MAX_flt))
				{
					return SetError(FString::Printf(
						TEXT("The recorded value of '%s' cannot be represented by the rig's float channel."), *Channel.Name));
				}
				Channel.Value = static_cast<double>(static_cast<float>(Recorded));
			}
		}
		for (const FRigMapperPoseValue& Value : Snapshots[SideIndex]->Values)
		{
			if (!NewIndex.Contains(Value.Name))
			{
				return SetError(FString::Printf(
					TEXT("The recorded channel '%s' is no longer exposed by this rig at the recorded frame. Recall was cancelled."),
					*Value.Name));
			}
		}
		for (const FRigMapperPoseValue& Selected : Selections[SideIndex]->Values)
		{
			const int32* RecordedValueIndex = RecordedIndex.Find(Selected.Name);
			if (!NewIndex.Contains(Selected.Name) || !RecordedValueIndex)
			{
				return SetError(FString::Printf(TEXT("Selected channel '%s' has no complete replay. Recall was cancelled."), *Selected.Name));
			}
			if (Selected.Value != Snapshots[SideIndex]->Values[*RecordedValueIndex].Value)
			{
				return SetError(FString::Printf(TEXT("Selected channel '%s' disagrees with its replay pose. Recall was cancelled."), *Selected.Name));
			}
		}
		// Neutral covers exactly the recorded frame's inventory: the rig's rest values, overridden by
		// the session's neutral where that channel still exists. Copying the old snapshot whole would
		// keep entries for dropped channels, which HasCustomNeutral reads as a custom neutral.
		Side.Neutral = Rests[SideIndex];
		FChannelIndexMap NeutralIndex;
		NeutralIndex.Reserve(Side.Neutral.Values.Num());
		for (int32 Index = 0; Index < Side.Neutral.Values.Num(); ++Index)
		{
			NeutralIndex.Add(Side.Neutral.Values[Index].Name, Index);
		}
		for (const FRigMapperPoseValue& SessionNeutral : Current[SideIndex]->Neutral.Values)
		{
			if (const int32* NeutralValueIndex = NeutralIndex.Find(SessionNeutral.Name))
			{
				Side.Neutral.Values[*NeutralValueIndex].Value = SessionNeutral.Value;
			}
		}
		// Keep each channel's NeutralValue equal to the rebuilt snapshot. Channels the recalled frame
		// exposes but the current inventory lacked would otherwise keep their rest value, and resets
		// that read NeutralValue (New Group) would drop the session's custom neutral for them.
		for (FRigMapperAuthoringChannel& Channel : Side.Channels)
		{
			if (const int32* NeutralValueIndex = NeutralIndex.Find(Channel.Name))
			{
				Channel.NeutralValue = Side.Neutral.Values[*NeutralValueIndex].Value;
			}
		}
		if (!Drivers[SideIndex]->ApplyPose(Side, Error))
		{
			return SetError(Error);
		}
	}

	InvalidateProposal();
	SourceDriver = MoveTemp(Drivers[0]);
	TargetDriver = MoveTemp(Drivers[1]);
	SourceRestNeutral = MoveTemp(Rests[0]);
	TargetRestNeutral = MoveTemp(Rests[1]);
	Session.Source = MoveTemp(Sides[0]);
	Session.Target = MoveTemp(Sides[1]);
	NormalizeRuleForBlendEligibility();
	InvalidateChannelIndex();
	++SourceSideRevision;
	++TargetSideRevision;
	MarkEdited(false);
	UpdatePlacement();
	Status = FString::Printf(TEXT("Recalled '%s'."), *Label);
	return true;
}

bool FRigMapperPoseAuthoringViewModel::RemoveExample(int32 InIndex)
{
	if (!Session.Examples.IsValidIndex(InIndex))
	{
		return false;
	}
	const FString Label = Session.Examples[InIndex].Label;
	Session.ExampleReplays.RemoveAll([&Label](const FRigMapperAuthoringExampleReplay& Replay)
	{
		return Replay.Label.Equals(Label, ESearchCase::CaseSensitive);
	});
	Session.Examples.RemoveAt(InIndex);
	NormalizeRuleForBlendEligibility();
	MarkEdited(true);
	return true;
}

bool FRigMapperPoseAuthoringViewModel::StartNewMappingGroup()
{
	FRigMapperPoseAuthoringSession NewSession = Session;
	NewSession.GroupId = FGuid::NewGuid();
	NewSession.Examples.Reset();
	NewSession.ExampleReplays.Reset();
	NewSession.Label = TEXT("Pose mapping");
	bool bFrozeFrame = false;
	for (FRigMapperAuthoringSide* Side : { &NewSession.Source, &NewSession.Target })
	{
		// Sampled frames need curve overrides to show neutral without changing their animation time.
		if (Side->Settings.Provider == ERigMapperAuthoringProvider::AnimationFrame)
		{
			bFrozeFrame |= !Side->Settings.bFrozenFrame;
			Side->Settings.bFrozenFrame = true;
		}
		for (FRigMapperAuthoringChannel& Channel : Side->Channels)
		{
			Channel.Value = Channel.NeutralValue;
			Channel.bIncluded = false;
		}
	}
	if (IsConfigured())
	{
		// Stage both rigs before discarding examples or changing either live pose.
		if (!RestoreSession(MoveTemp(NewSession), false))
		{
			return false;
		}
	}
	else
	{
		Session = MoveTemp(NewSession);
	}
	NormalizeRuleForBlendEligibility();
	MarkEdited(true);
	Status = TEXT("New group started.");
	if (bFrozeFrame)
	{
		Status += TEXT(" Frames frozen at neutral.");
	}
	return true;
}

uint32 FRigMapperPoseAuthoringViewModel::ComputeGraphHash() const
{
	if (URigMapperDefinitionEditorGraph* CurrentGraph = Graph.Get())
	{
		TStrongObjectPtr<URigMapperDefinition> Scratch(
			NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient));
		CurrentGraph->ApplyToDefinition(Scratch.Get());
		return Scratch->ComputeContentHash();
	}
	return 0;
}

bool FRigMapperPoseAuthoringViewModel::BuildProposal()
{
	InvalidateProposal();
	FString Error;
	if (!IsConfigured() || !Graph.IsValid())
	{
		return SetError(TEXT("Configure both rigs in an open definition editor first."));
	}
	if (!FRigMapperPoseMappingService::BuildProposal(Session, Proposal, Error,
		UE::RigMapper::PoseAuthoring::View::CollectGraphFeatureNames(Graph.Get())))
	{
		return SetError(Error);
	}
	ProposalGraphHash = ComputeGraphHash();
	ProposalDefinition.Reset(NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient));
	ProposalDefinition->Inputs = Proposal.Inputs;
	ProposalDefinition->Features = Proposal.Features;
	ProposalDefinition->Outputs = Proposal.Outputs;
	if (!ProposalDefinition->Validate())
	{
		InvalidateProposal();
		return SetError(TEXT("The proposed runtime mapping did not validate. The graph was not changed."));
	}
	ProposalEvaluator.SetDefinition(ProposalDefinition.Get());
	bHasProposal = true;
	Status = TEXT("Proposal ready. Review, then commit.");
	return true;
}

bool FRigMapperPoseAuthoringViewModel::CompareProposal(bool bShowMapped)
{
	++Revision;
	bComparisonValid = false;
	if (!bShowMapped)
	{
		MappedDriver.Reset();
		bShowingMapped = false;
		UpdatePlacement();
		return true;
	}
	if (!bHasProposal)
	{
		return SetError(TEXT("Review a mapping proposal before showing its result."));
	}
	if (!MappedDriver)
	{
		TUniquePtr<FRigMapperPoseAuthoringDriver> NewMapped = MakeUnique<FRigMapperPoseAuthoringDriver>();
		FRigMapperAuthoringSide MappedSide;
		FString Error;
		if (!NewMapped->Initialize(*Scene, Session.Target.Settings, MappedSide, Error))
		{
			bShowingMapped = false;
			// The caller may have just destroyed the old mapped rig (SampleAnimation); recenter the pair.
			UpdatePlacement();
			return SetError(TEXT("Mapped target: ") + Error);
		}
		MappedDriver = MoveTemp(NewMapped);
	}
	bShowingMapped = true;
	if (!RefreshMappedPose())
	{
		MappedDriver.Reset();
		bShowingMapped = false;
		UpdatePlacement();
		return false;
	}
	UpdatePlacement();
	return true;
}

bool FRigMapperPoseAuthoringViewModel::RefreshMappedPose()
{
	bComparisonValid = false;
	if (!MappedDriver || !bHasProposal)
	{
		return false;
	}
	TMap<FName, float> SourceValues;
	for (const FString& Name : Proposal.Inputs)
	{
		const FRigMapperAuthoringChannel* Channel = FindChannel(true, Name);
		if (Channel)
		{
			SourceValues.Add(FName(*Name), static_cast<float>(Channel->Value));
		}
	}
	TMap<FName, float> Outputs;
	if (!ProposalEvaluator.EvaluatePose(SourceValues, Outputs))
	{
		MappedDriver.Reset();
		bShowingMapped = false;
		UpdatePlacement();
		return SetError(TEXT("The proposed mapping could not evaluate the current source pose."));
	}
	FRigMapperAuthoringSide MappedSide = Session.Target;
	MappedSide.Settings.bFrozenFrame = true;
	double LargestError = 0.0;
	int32 ComparedCount = 0;
	for (FRigMapperAuthoringChannel& Channel : MappedSide.Channels)
	{
		const float* MappedValue = Outputs.Find(FName(*Channel.Name));
		Channel.Value = MappedValue ? *MappedValue : Channel.NeutralValue;
		if (MappedValue && Channel.bIncluded)
		{
			const FRigMapperAuthoringChannel* Reference = FindChannel(false, Channel.Name);
			LargestError = FMath::Max(LargestError, FMath::Abs(Channel.Value - Reference->Value));
			++ComparedCount;
		}
	}
	FString Error;
	if (!MappedDriver->ApplyPose(MappedSide, Error))
	{
		MappedDriver.Reset();
		bShowingMapped = false;
		UpdatePlacement();
		return SetError(TEXT("Mapped target: ") + Error);
	}
	bComparisonValid = true;
	ComparisonSummary = FString::Printf(TEXT("%d targets compared; largest difference %.6g."), ComparedCount, LargestError);
	Status = ComparisonSummary;
	return true;
}

FString FRigMapperPoseAuthoringViewModel::GetComparisonSummary() const
{
	return CanCommitProposal() ? ComparisonSummary : FString();
}

bool FRigMapperPoseAuthoringViewModel::CommitProposal(bool bReplaceExistingOutputs)
{
	if (!CanCommitProposal() || !Graph.IsValid())
	{
		return SetError(TEXT("Review and successfully compare the proposed mapping before committing it."));
	}
	// An open definition editor does not resolve the conflict: the graph keeps its unapplied edits over the
	// external definition change, so committing into it would build on, and later save, stale content.
	if (Graph->HasSyncConflictWithDefinition())
	{
		return SetError(TEXT("The definition changed outside the graph while the graph has unapplied edits. Resolve that conflict before committing."));
	}
	// A clean graph can still be stale: script and JSON edits write the definition directly, and without an
	// open editor nothing rebuilds the graph. Committing into it would write the stale graph back over the
	// external change, so catch up first. A rebuild changes the graph hash, which forces a fresh review.
	Graph->SyncGraphFromDefinition();
	if (ProposalGraphHash != ComputeGraphHash())
	{
		InvalidateProposal();
		return SetError(TEXT("The graph changed after review. Review the mapping again before committing."));
	}
	// Graph notifications may invalidate our stored proposal during the commit.
	const FRigMapperPoseMappingProposal ReviewedProposal = Proposal;
	FString Error;
	if (!FRigMapperPoseMappingService::ApplyProposal(Graph.Get(), ReviewedProposal, bReplaceExistingOutputs, Error))
	{
		return SetError(Error);
	}
	InvalidateProposal();
	Status = TEXT("Mapping committed.");
	return true;
}

void FRigMapperPoseAuthoringViewModel::NotifyGraphEdited()
{
	// Readiness runs the proposal build against the graph's feature names, so its result can change
	// even without a proposal; revision readers must not see new readiness under an old revision.
	++Revision;
	bReadinessValid = false;
	// The same test CommitProposal applies: an edit that compiles to the same mapping, such as undoing a
	// comment removal, leaves the reviewed proposal valid.
	if (bHasProposal && ComputeGraphHash() != ProposalGraphHash)
	{
		InvalidateProposal();
		Status = TEXT("Graph changed. Review again.");
	}
}

void FRigMapperPoseAuthoringViewModel::UpdatePlacement()
{
	if (!IsConfigured())
	{
		return;
	}
	using namespace UE::RigMapper::PoseAuthoring::View;
	TArray<UDebugSkelMeshComponent*, TInlineAllocator<3>> Components = {
		SourceDriver->GetComponent(), TargetDriver->GetComponent()
	};
	if (bShowingMapped && MappedDriver && MappedDriver->GetComponent())
	{
		Components.Add(MappedDriver->GetComponent());
	}
	TArray<FBox, TInlineAllocator<3>> LocalBounds;
	double TotalWidth = 0.0;
	double WidestMesh = 0.0;
	for (const UDebugSkelMeshComponent* Component : Components)
	{
		const FBox Bounds = GetLocalFramingBounds(*Component);
		if (!Bounds.IsValid)
		{
			return;
		}
		LocalBounds.Add(Bounds);
		TotalWidth += Bounds.GetSize().X;
		WidestMesh = FMath::Max(WidestMesh, Bounds.GetSize().X);
	}
	const double Gap = FMath::Max(WidestMesh * 0.15, 0.1);
	TotalWidth += Gap * (Components.Num() - 1);
	double LeftEdge = -TotalWidth * 0.5;
	for (int32 Index = 0; Index < Components.Num(); ++Index)
	{
		const FBox& Bounds = LocalBounds[Index];
		const FVector Center = Bounds.GetCenter();
		const double HalfWidth = Bounds.GetExtent().X;
		// Align visible mesh bottoms, not skeleton origins; center two or three rigs around the camera's target.
		Components[Index]->SetWorldLocation(FVector(LeftEdge + HalfWidth - Center.X, -Center.Y, -Bounds.Min.Z));
		Components[Index]->UpdateBounds();
		LeftEdge += HalfWidth * 2.0 + Gap;
	}
	OnPlacementChanged.Broadcast();
}

bool FRigMapperPoseAuthoringViewModel::SaveSession(const FString& InFilename)
{
	if (!IsConfigured())
	{
		return SetError(TEXT("Configure a rig pair before saving the session."));
	}
	FString Error;
	if (!FRigMapperPoseAuthoringSessionIO::Save(InFilename, Session, Error))
	{
		return SetError(Error);
	}
	SessionFilename = InFilename;
	bDirty = false;
	// Dirty state and filename are reported with the revision; a reader must not see them change under it.
	++Revision;
	Status = TEXT("Session saved: ") + FPaths::GetCleanFilename(InFilename);
	return true;
}

bool FRigMapperPoseAuthoringViewModel::RestoreSide(
	const FRigMapperAuthoringSide& InSaved, FRigMapperAuthoringSide& InOutCurrent, FString& OutError)
{
	for (const FRigMapperAuthoringChannel& SavedChannel : InSaved.Channels)
	{
		FRigMapperAuthoringChannel* Current = InOutCurrent.Channels.FindByPredicate(
			[&SavedChannel](const FRigMapperAuthoringChannel& InChannel)
			{
				return InChannel.Name.Equals(SavedChannel.Name, ESearchCase::CaseSensitive);
			});
		if (!Current)
		{
			OutError = FString::Printf(TEXT("The saved channel '%s' is no longer exposed by this rig. Session was not replaced."),
				*SavedChannel.Name);
			return false;
		}
		if (!FMath::IsFinite(SavedChannel.Value) || FMath::Abs(SavedChannel.Value) > static_cast<double>(MAX_flt))
		{
			OutError = FString::Printf(TEXT("The saved channel '%s' has a value that cannot be represented by the rig's float channel."),
				*SavedChannel.Name);
			return false;
		}
		Current->Value = static_cast<double>(static_cast<float>(SavedChannel.Value));
		Current->NeutralValue = SavedChannel.NeutralValue;
		Current->bIncluded = SavedChannel.bIncluded;
		Current->MixerWeight = SavedChannel.MixerWeight;
	}
	InOutCurrent.Neutral = InSaved.Neutral;
	return true;
}

bool FRigMapperPoseAuthoringViewModel::RestoreSession(FRigMapperPoseAuthoringSession&& InSession, bool bRestoreSetup)
{
	TUniquePtr<FRigMapperPoseAuthoringDriver> NewSource = MakeUnique<FRigMapperPoseAuthoringDriver>();
	TUniquePtr<FRigMapperPoseAuthoringDriver> NewTarget = MakeUnique<FRigMapperPoseAuthoringDriver>();
	FRigMapperAuthoringSide SourceSide;
	FRigMapperAuthoringSide TargetSide;
	FString Error;
	if (!NewSource->Initialize(*Scene, InSession.Source.Settings, SourceSide, Error)
		|| !NewTarget->Initialize(*Scene, InSession.Target.Settings, TargetSide, Error))
	{
		return SetError(Error);
	}
	// The freshly initialized sides carry each rig's rest pose, before a saved custom neutral is restored.
	FRigMapperPoseSnapshot NewSourceRest = SourceSide.Neutral;
	FRigMapperPoseSnapshot NewTargetRest = TargetSide.Neutral;
	if (!RestoreSide(InSession.Source, SourceSide, Error)
		|| !RestoreSide(InSession.Target, TargetSide, Error)
		|| !NewSource->ApplyPose(SourceSide, Error)
		|| !NewTarget->ApplyPose(TargetSide, Error))
	{
		return SetError(Error);
	}
	InSession.Source = MoveTemp(SourceSide);
	InSession.Target = MoveTemp(TargetSide);
	InvalidateProposal();
	SourceDriver = MoveTemp(NewSource);
	TargetDriver = MoveTemp(NewTarget);
	if (bRestoreSetup)
	{
		SourceRestNeutral = MoveTemp(NewSourceRest);
		TargetRestNeutral = MoveTemp(NewTargetRest);
	}
	Session = MoveTemp(InSession);
	InvalidateChannelIndex();
	++SourceSideRevision;
	++TargetSideRevision;
	if (bRestoreSetup)
	{
		++ConfigurationRevision;
		AdoptDraftsFromSession();
	}
	++Revision;
	bReadinessValid = false;
	bCustomNeutralValid = false;
	UpdatePlacement();
	return true;
}

bool FRigMapperPoseAuthoringViewModel::LoadSession(const FString& InFilename)
{
	if (bClosed)
	{
		return false;
	}
	FRigMapperPoseAuthoringSession Loaded;
	FString Error;
	if (!FRigMapperPoseAuthoringSessionIO::Load(InFilename, Loaded, Error))
	{
		return SetError(Error);
	}
	if (!Loaded.DefinitionPath.Equals(Session.DefinitionPath, ESearchCase::CaseSensitive))
	{
		return SetError(TEXT("This session belongs to a different RigMapper definition. Open that definition before loading it."));
	}
	const UE::RigMapper::PoseAuthoring::FRigMapperSessionMigration Migration =
		UE::RigMapper::PoseAuthoring::MigrateSessionToCurrentSchema(Loaded);
	if (!Migration.UninspectableMeshes.IsEmpty())
	{
		// Editing an unmigrated session would save the user's empty post-process choices under the old
		// meaning; refuse instead, leaving the file and the current session untouched.
		return SetError(FString::Printf(TEXT("This session uses an older format and must be upgraded, but these paths could not "
			"be loaded as skeletal meshes: %s. Restore them and load the session again."),
			*FString::Join(Migration.UninspectableMeshes, TEXT(", "))));
	}
	if (!RestoreSession(MoveTemp(Loaded)))
	{
		return false;
	}
	SessionFilename = InFilename;
	// Filled fields differ from the file; keep the session dirty so the upgrade is saved rather than
	// re-derived from whatever post-process the mesh has on the next load.
	bDirty = Migration.FilledCount > 0;
	Status = TEXT("Session restored.");
	if (Migration.FilledCount > 0)
	{
		Status += FString::Printf(TEXT(" Upgraded %d post-process field(s); save to keep."), Migration.FilledCount);
	}
	return true;
}

void FRigMapperPoseAuthoringViewModel::SetActive(bool bInActive)
{
	Scene->SetActive(bInActive && !bClosed);
}

void FRigMapperPoseAuthoringViewModel::Shutdown()
{
	if (!bClosed)
	{
		bClosed = true;
		if (URigMapperDefinition* Definition = MeshSelectionDefinition.Get())
		{
			Definition->OnPreviewMeshesChanged.Remove(PreviewMeshesChangedHandle);
		}
		PreviewMeshesChangedHandle.Reset();
		MeshSelectionDefinition.Reset();
		Scene->SetActive(false);
		InvalidateProposal();
		SourceDriver.Reset();
		TargetDriver.Reset();
		Graph.Reset();
		bReadinessValid = false;
		bCustomNeutralValid = false;
	}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseAuthoringRevisionSignalsTest,
	"RigMapper.CrossRig.PoseAuthoring.RevisionSignals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseAuthoringRevisionSignalsTest::RunTest(const FString& Parameters)
{
	// The Pose Pairs panel polls these counters; each must move only for the changes it names.
	FRigMapperPoseAuthoringViewModel ViewModel(nullptr);
	const uint64 Revision = ViewModel.GetRevision();
	const uint64 ConfigurationRevision = ViewModel.GetConfigurationRevision();
	const uint64 SourceRevision = ViewModel.GetSideRevision(true);
	const uint64 TargetRevision = ViewModel.GetSideRevision(false);
	const uint32 ChannelRevision = ViewModel.GetChannelRevision();

	TestFalse(TEXT("Configure without meshes fails"),
		ViewModel.Configure(FRigMapperAuthoringRigSettings(), FRigMapperAuthoringRigSettings()));
	TestEqual(TEXT("A failed configure does not replace the rig pair"), ViewModel.GetConfigurationRevision(), ConfigurationRevision);
	TestEqual(TEXT("A failed configure does not replace the source side"), ViewModel.GetSideRevision(true), SourceRevision);
	TestEqual(TEXT("A failed configure does not replace the target side"), ViewModel.GetSideRevision(false), TargetRevision);
	TestFalse(TEXT("Saving an unconfigured session fails"), ViewModel.SaveSession(FPaths::Combine(FPaths::ProjectSavedDir(),
		TEXT("RigMapperRevisionSignals.posepairs.json"))));
	TestEqual(TEXT("A failed save leaves the revision unchanged"), ViewModel.GetRevision(), Revision);

	ViewModel.NotifyGraphEdited();
	TestTrue(TEXT("A graph edit advances the revision because readiness depends on the graph"), ViewModel.GetRevision() > Revision);
	TestEqual(TEXT("A graph edit does not rebuild channel lists"), ViewModel.GetChannelRevision(), ChannelRevision);
	TestEqual(TEXT("A graph edit does not replace the rig pair"), ViewModel.GetConfigurationRevision(), ConfigurationRevision);

	const uint64 BeforeGroup = ViewModel.GetRevision();
	ViewModel.StartNewMappingGroup();
	TestTrue(TEXT("A new group advances the revision"), ViewModel.GetRevision() > BeforeGroup);
	TestNotEqual(TEXT("A new group is a structural change (example rows refresh)"), ViewModel.GetChannelRevision(), ChannelRevision);
	TestEqual(TEXT("A new group keeps the setup drafts"), ViewModel.GetConfigurationRevision(), ConfigurationRevision);
	TestEqual(TEXT("A new group keeps the source frame"), ViewModel.GetSideRevision(true), SourceRevision);
	ViewModel.Shutdown();
	return true;
}
#endif
