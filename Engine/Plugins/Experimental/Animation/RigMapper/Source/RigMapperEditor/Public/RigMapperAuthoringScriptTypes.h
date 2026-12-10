// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/Guid.h"
#include "RigMapperDefinition.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"
#include "UObject/SoftObjectPath.h"

#include "RigMapperAuthoringScriptTypes.generated.h"

class URigMapperDefinition;

/** How a rig in a Pose Pairs session is posed. */
UENUM(BlueprintType)
enum class ERigMapperScriptProvider : uint8
{
	/** Animation curves declared on the mesh, its rig and its PoseAsset. */
	RawCurves,
	/** Animation controls of a Control Rig (the mesh default rig when ControlRig is empty). */
	ControlCurves,
	/** Curves sampled from an Animation Sequence frame; edit them after freezing the frame. */
	AnimationFrame
};

/** How source channels contribute when fitting each target channel. */
UENUM(BlueprintType)
enum class ERigMapperScriptRule : uint8
{
	/** Fit each target independently from its recorded co-occurring sources. */
	Independent,
	/** Use authored source mixer weights for multi-source target candidates. */
	CombinedExpression
};

/** Draft asset field that ClearRigDraftFields can explicitly clear. */
UENUM(BlueprintType)
enum class ERigMapperScriptRigDraftField : uint8
{
	Mesh,
	ControlRig,
	PostProcessAnimBlueprint,
	PoseAsset,
	Animation
};

/** Assets that set up one rig of a Pose Pairs session. Empty fields mean "none", except ControlRig for Control Curves. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptRigSettings
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperAuthoring")
	FSoftObjectPath Mesh;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperAuthoring")
	ERigMapperScriptProvider Provider = ERigMapperScriptProvider::RawCurves;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperAuthoring")
	FSoftObjectPath ControlRig;

	/** Runs after posing to deform the mesh (e.g. RigLogic). Mutually exclusive with PoseAsset. */
	UPROPERTY(BlueprintReadWrite, Category = "RigMapperAuthoring")
	FSoftObjectPath PostProcessAnimBlueprint;

	/** Deforms the mesh from pose weights instead of a post-process. Not supported with Animation Frame. */
	UPROPERTY(BlueprintReadWrite, Category = "RigMapperAuthoring")
	FSoftObjectPath PoseAsset;

	/** Required for Animation Frame. */
	UPROPERTY(BlueprintReadWrite, Category = "RigMapperAuthoring")
	FSoftObjectPath Animation;

	/** Animation Frame sample time. */
	UPROPERTY(BlueprintReadWrite, Category = "RigMapperAuthoring")
	double TimeSeconds = 0.0;
};

/** Settings with the mesh's attached assets filled in, and whether they can start a session. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptRigSetup
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FRigMapperScriptRigSettings Settings;

	/** Empty when the settings pass preflight; otherwise what to change. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString PreflightError;

	/** Which post-process, PoseAsset and Control Rig run, and which came from the mesh. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString Summary;
};

/** One posable channel of a configured rig. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptChannelInfo
{
	GENERATED_BODY()

	/** Exact, case-sensitive channel name; use it verbatim in edits. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString Name;

	/** Where the channel comes from (curve metadata, rig curve, PoseAsset weight, control). */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString Origin;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	double Value = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	double NeutralValue = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	double SliderMin = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	double SliderMax = 1.0;

	/** Selected for the next example; recorded examples keep their own selections. Cleared by AddExample. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bIncluded = false;

	/** False for an Animation Frame rig that has not been frozen. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bEditable = true;

	/** Source channels only: manual blend weight used by the CombinedExpression rule (see SetMixerWeights). */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	double MixerWeight = 1.0;
};

/** A value to set on one channel. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptChannelValue
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperAuthoring")
	FString Name;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperAuthoring")
	double Value = 0.0;
};

/** State of the Pose Pairs session of one definition. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptSessionInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	TObjectPtr<URigMapperDefinition> Definition;

	/** Whether this definition currently has an open authoring session. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bExists = false;

	/** Whether the requested operation succeeded. A successful read can report bExists=false. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bSucceeded = false;

	/** Changes on every edit from any caller; pass it as ExpectedRevision to reject a stale edit. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	int64 Revision = 0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bConfigured = false;

	/** Unsaved authoring changes (the session file, not the definition asset). */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bDirty = false;

	/** Last status or error message, as shown in the Pose Pairs tab. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString Status;

	/** 1 choose channels, 2 pose both rigs, 3 add examples, 4 review. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	int32 ReadinessStep = 1;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bReadyToReview = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString ReadinessMessage;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	TArray<FString> ExampleLabels;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bHasProposal = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString ProposalSummary;

	/** Mapping name used for generated graph nodes (see SetMappingLabel). */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString MappingLabel;

	/** True when the neutral pair differs from the rigs' rest poses (see SetCurrentPoseAsNeutral). */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bHasCustomNeutral = false;

	/** True when the configured source Animation Frame is frozen, so its channels are editable. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bSourceFrameFrozen = false;

	/** True when the configured target Animation Frame is frozen, so its channels are editable. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bTargetFrameFrozen = false;

	/** Configured source rig (empty until ConfigureRigs / ConfigureRigsFromDrafts). */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FRigMapperScriptRigSettings Source;

	/** Configured target rig (empty until ConfigureRigs / ConfigureRigsFromDrafts). */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FRigMapperScriptRigSettings Target;

	/** Rig setup being chosen in the Pose Pairs tab's Rig Setup pages; shared with SetRigDraft. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FRigMapperScriptRigSettings DraftSource;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FRigMapperScriptRigSettings DraftTarget;

	/** Empty when Start Posing (ConfigureRigsFromDrafts) can proceed; otherwise what the drafts still need. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString DraftSetupError;
};

/** One target channel proposed for a source channel by name similarity. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptChannelMatch
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString SourceName;

	/** Best target channel, or empty when nothing scored above MinConfidence. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString TargetName;

	/** Name-similarity score in [0,1]. Says the names describe the same thing, never how strongly one drives the other. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	double Confidence = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString Evidence;

	/** Runner-up target channels, best first. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	TArray<FString> Alternatives;
};

/** One asset currently selected in the Content Browser. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptSelectedAsset
{
	GENERATED_BODY()

	/** Object path (`/Game/Folder/Name.Name`). */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString AssetPath;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString ClassName;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bIsSkeletalMesh = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bIsRigMapperDefinition = false;
};

/** One output of a Pose Pairs proposal and the proposed feature that would drive it. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptProposalOutput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString Output;

	/** Name of the feature in Features (or of an input) that drives Output. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString Driver;
};

/** The reviewed Pose Pairs proposal of one definition, as the data CommitProposal would add to the graph. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptProposalInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString Status;

	/** Session revision this proposal belongs to; pass it as CommitProposal's ExpectedRevision. -1 without a session. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	int64 Revision = -1;

	/** True once ReviewProposal built a proposal, even if comparing it then failed; see bCanCommit. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bHasProposal = false;

	/**
	 * True when the proposal has been compared against the target and may be committed. CommitProposal still
	 * refuses it if the graph changed after review.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	bool bCanCommit = false;

	/** Mapping group the proposal's nodes are tagged with. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FGuid GroupId;

	/** The fit and its largest difference, as shown in the Pose Pairs panel. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FString Summary;

	/** Input channels the proposal reads. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	TArray<FString> Inputs;

	/** Features the proposal adds: weighted sums with their weights and ranges, SDKs with their keys. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	FRigMapperFeatureDefinitions Features;

	/** Sorted by output name. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAuthoring")
	TArray<FRigMapperScriptProposalOutput> Outputs;
};
