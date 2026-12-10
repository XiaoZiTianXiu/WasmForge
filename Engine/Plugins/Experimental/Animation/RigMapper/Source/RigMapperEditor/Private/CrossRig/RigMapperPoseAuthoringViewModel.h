// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AdvancedPreviewScene.h"
#include "CrossRig/RigMapperPoseAuthoringTypes.h"
#include "CrossRig/RigMapperPreviewEvaluator.h"
#include "UObject/StrongObjectPtr.h"

class FRigMapperPoseAuthoringDriver;
class URigMapperDefinitionEditorGraph;

/** One isolated preview world for the authoring session, not the mapping-driven Preview tab. */
class FRigMapperPoseAuthoringScene : public FAdvancedPreviewScene
{
public:
	FRigMapperPoseAuthoringScene();
	virtual void Tick(float InDeltaTime) override;
	void SetActive(bool bInActive);

private:
	bool bActive = true;
};

class FRigMapperPoseAuthoringViewModel : public TSharedFromThis<FRigMapperPoseAuthoringViewModel>
{
public:
	/** Plain-language state of the current mapping group, derived from the same checks Review performs. */
	struct FReadiness
	{
		bool bReady = false;
		/** 1 choose channels, 2 pose both rigs, 3 add examples, 4 review. */
		int32 Step = 1;
		FString Message;
	};

	explicit FRigMapperPoseAuthoringViewModel(URigMapperDefinitionEditorGraph* InGraph);
	~FRigMapperPoseAuthoringViewModel();

	const FRigMapperPoseAuthoringSession& GetSession() const;
	const FRigMapperAuthoringSide& GetSide(bool bSource) const;
	const FRigMapperAuthoringChannel* FindChannel(bool bSource, const FString& InName) const;
	TSharedRef<FRigMapperPoseAuthoringScene> GetScene() const;
	FBox GetPreviewBounds() const;
	bool IsConfigured() const;
	bool IsDirty() const;
	bool HasProposal() const;
	bool CanCommitProposal() const;
	bool IsShowingMapped() const;
	const FString& GetStatus() const;
	/** Targets compared and the largest difference of the last successful comparison; empty until one succeeds. */
	FString GetComparisonSummary() const;
	const FString& GetSessionFilename() const;
	const FString& GetProposalSummary() const;
	/** The reviewed proposal; meaningful only while HasProposal(). */
	const FRigMapperPoseMappingProposal& GetProposal() const
	{
		return Proposal;
	}
	const FReadiness& GetReadiness() const;
	/** Whether a multi-source blend rule can be selected for the current draft or recorded evidence. */
	bool CanUseManualBlendWeights() const;
	/** True when the neutral pair differs from the rigs' rest poses. */
	bool HasCustomNeutral() const;
	/** Bumped whenever channel lists or inclusion may have changed; pose-value edits do not bump it. */
	uint32 GetChannelRevision() const;
	/**
	 * Bumped by every change to session state, pose values, proposal, readiness inputs (graph edits) or
	 * save state, from any caller (UI or script).
	 */
	uint64 GetRevision() const;
	/** Bumped only when the rig pair is replaced from new settings (Configure, Load Session); views re-adopt their setup drafts. */
	uint64 GetConfigurationRevision() const;
	/** Bumped when one side's rig or frame is replaced (configure, load, example recall, frame sampling). */
	uint64 GetSideRevision(bool bSource) const;

	/**
	 * Rig setup being chosen before Start Posing (the Rig Setup pages' pickers). Shared by the Pose Pairs
	 * tab and scripts so an assistant can pre-fill a mesh the user then completes by hand. Independent of
	 * the configured rigs until Configure; Configure and LoadSession re-adopt the configured settings.
	 */
	const FRigMapperAuthoringRigSettings& GetDraft(bool bSource) const;
	/** Bumped by every draft change from any caller. */
	uint64 GetDraftRevision() const;
	/**
	 * Pick a mesh the way the Rig Setup page does: fields matching the previous mesh's defaults are
	 * refreshed from the new mesh; explicit picks are kept. Re-picking the current mesh is a no-op, so it
	 * keeps explicit picks rather than re-applying defaults.
	 * @return False, with the reason as the status and the draft unchanged, if the user cannot see or reference the mesh
	 * or the definition cannot hold it.
	 */
	bool SetDraftMesh(bool bSource, const FSoftObjectPath& InMesh);
	/** Choose how the rig is posed; drops fields the provider cannot use, fills the mesh default Control Rig. */
	void SetDraftProvider(bool bSource, ERigMapperAuthoringProvider InProvider);
	/** Set one non-mesh asset field (ControlRig, post-process, PoseAsset, Animation) or the frame time. */
	void SetDraftControlRig(bool bSource, const FSoftObjectPath& InAsset);
	void SetDraftPostProcessAnimBlueprint(bool bSource, const FSoftObjectPath& InAsset);
	void SetDraftPoseAsset(bool bSource, const FSoftObjectPath& InAsset);
	void SetDraftAnimation(bool bSource, const FSoftObjectPath& InAsset, double InTimeSeconds);
	/** Provider/deformation preflight of both drafts; empty when Start Posing may proceed. */
	FString GetDraftSetupError() const;
	/** Start Posing: Configure from the drafts. */
	bool ConfigureFromDrafts();

	/** Replaces the rigs only after both drivers initialize successfully. Starts a new mapping group. */
	bool Configure(const FRigMapperAuthoringRigSettings& InSource, const FRigMapperAuthoringRigSettings& InTarget);
	bool SetChannelValue(bool bSource, const FString& InName, double InValue);
	/**
	 * Validates every edit first (configured rig, existing editable channel, finite float-representable
	 * value, no duplicate names) and applies the pose once. Nothing changes when any edit is rejected.
	 */
	bool SetChannelValues(bool bSource, const TArray<TPair<FString, double>>& InValues);
	void SetChannelIncluded(bool bSource, const FString& InName, bool bIncluded);
	bool SetMixerWeight(const FString& InName, double InWeight);
	/** Trims the label; rejects an empty result. */
	bool SetLabel(const FString& InLabel);
	void SetRule(ERigMapperAuthoringRule InRule);
	bool ResetPose(bool bSource, bool bIncludedOnly);
	bool SetCurrentPoseAsNeutral();
	bool RevertNeutralToRest();
	void ExcludeChannels(bool bSource, const TArray<FString>& InNames);
	bool SampleAnimation(bool bSource, double InTimeSeconds);
	bool FreezeAnimation(bool bSource);

	/** Capture selected channels, including explicit zeros, then clear selections for the next example. */
	bool AddExample(const FString& InLabel);
	/** Replace an example's fitting evidence and full replay with the current pose; retain its label and position. */
	bool UpdateExample(int32 InIndex);
	/** Rename an example and its associated replay atomically. */
	bool RenameExample(int32 InIndex, const FString& InNewLabel);
	/** Clear draft selections; preserve live poses and examples. A blend-rule fallback invalidates the reviewed mapping. */
	bool StartNewExample();
	bool RestoreExample(int32 InIndex);
	bool RemoveExample(int32 InIndex);
	/** Reset both poses to the current neutral and clear examples and selections; preserve committed mappings. */
	bool StartNewMappingGroup();

	bool BuildProposal();
	bool CompareProposal(bool bShowMapped);
	bool CommitProposal(bool bReplaceExistingOutputs);
	void NotifyGraphEdited();

	bool SaveSession(const FString& InFilename);
	bool LoadSession(const FString& InFilename);
	void SetActive(bool bInActive);
	void Shutdown();

	FSimpleMulticastDelegate OnPlacementChanged;

private:
	static uint64 MakeSessionRevisionBase();
	bool SetError(const FString& InError);
	void NormalizeRuleForBlendEligibility();
	void ClearExampleSelection();
	void MarkEdited(bool bInvalidateProposal);
	void MarkDraftEdited();
	/** Copies the configured sides into the drafts; frozen state is session, not setup. */
	void AdoptDraftsFromSession();
	void AdoptSharedMeshes();
	void PublishSharedMeshes();
	void ReplaceDraftMesh(bool bSource, const FSoftObjectPath& InMesh);
	FRigMapperAuthoringRigSettings& GetDraftMutable(bool bSource);
	/** Dirty without rebuilding readiness when examples already exist (live slider values). */
	void MarkPoseValueEdited();
	void InvalidateProposal();
	void RebuildChannelIndex() const;
	void InvalidateChannelIndex();
	FRigMapperAuthoringChannel* FindChannelMutable(bool bSource, const FString& InName);
	void UpdatePlacement();
	bool RefreshMappedPose();
	uint32 ComputeGraphHash() const;
	bool RestoreSession(FRigMapperPoseAuthoringSession&& InSession, bool bRestoreSetup = true);
	static FRigMapperPoseSnapshot MakeSnapshot(const FRigMapperAuthoringSide& InSide, bool bIncludedOnly);
	static bool RestoreSide(const FRigMapperAuthoringSide& InSaved, FRigMapperAuthoringSide& InOutCurrent, FString& OutError);

	TWeakObjectPtr<URigMapperDefinitionEditorGraph> Graph;
	TWeakObjectPtr<URigMapperDefinition> MeshSelectionDefinition;
	FDelegateHandle PreviewMeshesChangedHandle;
	bool bPublishingMeshSelection = false;
	TSharedPtr<FRigMapperPoseAuthoringScene> Scene;
	TUniquePtr<FRigMapperPoseAuthoringDriver> SourceDriver;
	TUniquePtr<FRigMapperPoseAuthoringDriver> TargetDriver;
	TUniquePtr<FRigMapperPoseAuthoringDriver> MappedDriver;
	TStrongObjectPtr<URigMapperDefinition> ProposalDefinition;
	FRigMapperPreviewEvaluator ProposalEvaluator;
	FRigMapperPoseAuthoringSession Session;
	FRigMapperPoseMappingProposal Proposal;
	FRigMapperAuthoringRigSettings DraftSource;
	FRigMapperAuthoringRigSettings DraftTarget;
	mutable FString CachedDraftSetupError;
	mutable bool bDraftSetupErrorValid = false;
	FString Status;
	FString SessionFilename;
	uint32 ProposalGraphHash = 0;
	bool bDirty = false;
	bool bHasProposal = false;
	bool bShowingMapped = false;
	bool bComparisonValid = false;
	FString ComparisonSummary;
	bool bClosed = false;
	FRigMapperPoseSnapshot SourceRestNeutral;
	FRigMapperPoseSnapshot TargetRestNeutral;
	mutable FReadiness CachedReadiness;
	mutable bool bReadinessValid = false;
	mutable bool bCustomNeutralValid = false;
	mutable bool bCachedCustomNeutral = false;

	struct FCaseSensitiveNameKeyFuncs : TDefaultMapKeyFuncs<FString, int32, false>
	{
		static FORCEINLINE bool Matches(KeyInitType A, KeyInitType B)
		{
			return A.Equals(B, ESearchCase::CaseSensitive);
		}
		static FORCEINLINE uint32 GetKeyHash(KeyInitType Key)
		{
			return GetTypeHash(Key);
		}
	};
	using FChannelIndexMap = TMap<FString, int32, FDefaultSetAllocator, FCaseSensitiveNameKeyFuncs>;
	mutable FChannelIndexMap SourceChannelIndex;
	mutable FChannelIndexMap TargetChannelIndex;
	mutable bool bChannelIndexValid = false;
	mutable uint64 LastMissRebuildFrame = MAX_uint64;
	uint32 ChannelRevision = 0;
	/** Starts at a base no other session in this editor run uses, so a revision read from a closed session never matches. */
	uint64 Revision = MakeSessionRevisionBase();
	uint64 ConfigurationRevision = 0;
	uint64 SourceSideRevision = 0;
	uint64 TargetSideRevision = 0;
	uint64 DraftRevision = 0;
};
