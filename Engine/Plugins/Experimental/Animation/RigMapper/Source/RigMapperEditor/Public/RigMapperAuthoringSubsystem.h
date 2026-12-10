// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "CrossRig/RigMapperSemanticMatcher.h"
#include "EditorSubsystem.h"
#include "RigMapperAuthoringScriptTypes.h"
#include "Templates/SharedPointer.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/ObjectKey.h"

#include "RigMapperAuthoringSubsystem.generated.h"

#define UE_API RIGMAPPEREDITOR_API

class FRigMapperPoseAuthoringViewModel;
class URigMapperDefinition;

/**
 * Shared Pose Pairs authoring for the definition editor, Python
 * (unreal.get_editor_subsystem(unreal.RigMapperAuthoringSubsystem)) and AI assistants.
 *
 * There is one session per definition, shared with the Pose Pairs tab, so edits made here appear
 * there and the other way around. A session works without the editor open; it uses the definition's
 * editor graph, which is created if the definition has none.
 *
 * Typical flow: OpenSession, ResolveRigSetup for each rig, ConfigureRigs, ListChannels, SetChannelsIncluded,
 * SetChannelValues on both rigs, AddExample (clears selections; select channels again for each example),
 * ReviewProposal, CommitProposal, then save the
 * definition asset normally. To work alongside a user in the Pose Pairs tab, pre-fill its Rig Setup
 * pages with SetRigDraft (the user completes the pickers by hand) and start with ConfigureRigsFromDrafts. Commit changes the graph and, without an editor, applies it to the definition;
 * it never saves the asset. Session edits are not undoable. Two definition edits are: graph commits, and
 * the definition's preview meshes, which follow the rig meshes chosen here and dirty the definition.
 *
 * Failed calls raise a script error and return bSucceeded=false with a Status explaining why. Reads
 * never open sessions. Writes require OpenSession first. Destructive calls require explicit discard consent.
 * For calls with ExpectedRevision, pass the Revision you last read to reject an edit made against
 * a session that changed since (-1 skips the check).
 */
UCLASS(MinimalAPI)
class URigMapperAuthoringSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	//~ Begin USubsystem Interface
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;
	//~ End USubsystem Interface

	//~ Begin IToolsetProvider Interface
	virtual bool UsesInstanceDispatch() const override
	{
		// Sessions live on the editor-owned subsystem, so tools must run on it rather than on the CDO.
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
	//~ End IToolsetProvider Interface

	/** The definition's session, created on first use. Shared by the Pose Pairs tab and scripts. */
	UE_API TSharedPtr<FRigMapperPoseAuthoringViewModel> GetOrCreateSession(URigMapperDefinition* InDefinition);

	/** Ends a session and frees its preview rigs. Called when the definition editor closes. */
	UE_API void ShutdownSession(const URigMapperDefinition* InDefinition);

	/**
	 * State of the definition's Pose Pairs session. Returns bExists=false if none is open; never creates a session or graph.
	 *
	 * @param Definition The RigMapper definition being authored.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo GetSession(URigMapperDefinition* Definition);

	/**
	 * Open an empty Pose Pairs session if needed, creating its editor graph if absent. Existing sessions are unchanged.
	 *
	 * @param Definition The RigMapper definition being authored.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo OpenSession(URigMapperDefinition* Definition);

	/** Every live open Pose Pairs session; dead entries are skipped without shutting them down. */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperAuthoring")
	UE_API TArray<FRigMapperScriptSessionInfo> ListSessions();

	/**
	 * Fill in the assets attached to a rig's mesh, the same way picking the mesh in the Pose Pairs tab
	 * does: its post-process AnimBlueprint (or else one attached PoseAsset), and for Control Curves its
	 * default Control Rig. Fields already set are kept. Returns whether the result can start a session.
	 *
	 * @param Settings Rig settings with at least Mesh and Provider set.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptRigSetup ResolveRigSetup(const FRigMapperScriptRigSettings& Settings);

	/**
	 * Channels of one configured rig.
	 *
	 * @param Definition The definition whose session to read.
	 * @param bSource True for the source rig, false for the target rig.
	 * @param NameFilter Case-insensitive; a pattern with * or ? matches whole names, anything else matches a substring. Empty matches all.
	 * @param bIncludedOnly Only channels selected for the next example (not the union of recorded examples).
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperAuthoring")
	UE_API TArray<FRigMapperScriptChannelInfo> ListChannels(URigMapperDefinition* Definition, bool bSource,
		const FString& NameFilter = TEXT(""), bool bIncludedOnly = false);

	/**
	 * Build both rigs. Replaces the current rigs and starts a new mapping group (clears examples) only if
	 * both rigs initialize; otherwise the session is unchanged. Requires explicit discard consent when
	 * replacing configured rigs, examples or dirty authoring state.
	 * @param bDiscardExisting Opt in to discarding existing authoring state (not undoable).
	 *
	 * @param Definition The definition being authored.
	 * @param Source Source rig; use ResolveRigSetup to fill in mesh-attached assets first.
	 * @param Target Target rig (the desired result).
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo ConfigureRigs(URigMapperDefinition* Definition, const FRigMapperScriptRigSettings& Source,
		const FRigMapperScriptRigSettings& Target, int64 ExpectedRevision = -1, bool bDiscardExisting = false);

	/**
	 * Fill part of the Pose Pairs tab's Rig Setup for one rig without configuring it. The user (or a
	 * later call) completes the rest by hand; the tab shows the result immediately. A non-empty Mesh is
	 * picked the way the tab's picker does (mesh-attached assets fill empty fields, and a mesh refresh can
	 * clear ControlRig when the current provider does not use it); with bSetProvider, Provider is applied
	 * the way its combo does; other non-empty fields override. Empty fields keep their current value.
	 *
	 * @param Definition The definition being authored.
	 * @param bSource True for the source rig, false for the target rig.
	 * @param Settings Fields to apply.
	 * @param bSetProvider Apply Settings.Provider. When false the draft keeps its provider and provider-specific fields.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo SetRigDraft(URigMapperDefinition* Definition, bool bSource,
		const FRigMapperScriptRigSettings& Settings, bool bSetProvider = false, int64 ExpectedRevision = -1);

	/**
	 * Explicitly clear selected draft asset fields. Unlike SetRigDraft, this accepts a field list because
	 * empty Settings fields mean "keep" there. The list must be non-empty and contain no duplicates.
	 * Clearing Mesh follows the tab's mesh-picker behavior: it clears PostProcessAnimBlueprint and PoseAsset
	 * picks even when the mesh is already empty. A mesh change also refreshes inherited defaults and clears
	 * ControlRig when the current provider does not use it (Raw Curves or Animation Frame); an unchanged,
	 * already-empty mesh does not trigger that provider-specific refresh. Clear either deformation field without
	 * changing the mesh by listing it directly. Clearing Animation also resets its sample time to zero. Other
	 * omitted fields and the configured rigs/examples stay unchanged, except for the picker side effects above.
	 *
	 * @param Definition The definition being authored.
	 * @param bSource True for the source rig, false for the target rig.
	 * @param Fields Draft asset fields to clear.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo ClearRigDraftFields(URigMapperDefinition* Definition, bool bSource,
		const TArray<ERigMapperScriptRigDraftField>& Fields, int64 ExpectedRevision = -1);

	/**
	 * Start Posing: build both rigs from the Rig Setup drafts (SetRigDraft and the tab's pickers). Same
	 * discard consent and outcome as ConfigureRigs; DraftSetupError on the session says why it cannot start.
	 *
	 * @param Definition The definition being authored.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 * @param bDiscardExisting Opt in to discarding existing authoring state (not undoable).
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo ConfigureRigsFromDrafts(URigMapperDefinition* Definition, int64 ExpectedRevision = -1,
		bool bDiscardExisting = false);

	/**
	 * Propose target channels for source channels by name similarity (the Cross-Rig semantic matcher).
	 * Names only: a match says the two channels describe the same thing, never how strongly one should
	 * drive the other. Mirrored sides are never proposed. Review before including anything.
	 *
	 * @param Definition The definition whose configured session to read.
	 * @param SourceNames Exact source channel names (see ListChannels).
	 * @param MinConfidence Lowest score to report, in [0,1]; 0 uses the matcher default.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperAuthoring")
	UE_API TArray<FRigMapperScriptChannelMatch> SuggestChannelMatches(URigMapperDefinition* Definition,
		const TArray<FString>& SourceNames, double MinConfidence = 0.0);

	/**
	 * SuggestChannelMatches with every matcher setting: extra aliases and noise tokens for unfamiliar rig
	 * vocabularies, the confidence threshold, runner-up count, side penalty and opposed-direction rejection.
	 * Mirrored sides are never proposed.
	 *
	 * @param Definition The definition whose configured session to read.
	 * @param SourceNames Exact source channel names (see ListChannels).
	 * @param Config Matcher settings; MinConfidence and UnmatchedSidePenalty must be in [0,1], MaxAlternativesPerTarget >= 0.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperAuthoring")
	UE_API TArray<FRigMapperScriptChannelMatch> SuggestChannelMatchesWithConfig(URigMapperDefinition* Definition,
		const TArray<FString>& SourceNames, const FRigMapperSemanticMatcherConfig& Config);

	/**
	 * Pose one rig: set several channels at once and evaluate the rig once. Every value is checked
	 * first; if any is rejected (unknown or read-only channel, non-finite value, duplicate name),
	 * nothing changes.
	 *
	 * @param Definition The definition being authored.
	 * @param bSource True for the source rig, false for the target rig.
	 * @param Values Exact channel names (see ListChannels) and absolute values.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo SetChannelValues(URigMapperDefinition* Definition, bool bSource,
		const TArray<FRigMapperScriptChannelValue>& Values, int64 ExpectedRevision = -1);

	/**
	 * Select channels to record in the next example, independently of their values. Selected zeros are
	 * recorded; unselected channels are absent, not zero. Does not change existing examples or a reviewed
	 * mapping. Unknown names are rejected and nothing changes. AddExample clears these selections.
	 *
	 * @param Definition The definition being authored.
	 * @param bSource True for the source rig, false for the target rig.
	 * @param Names Exact channel names.
	 * @param bIncluded True to include, false to exclude.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo SetChannelsIncluded(URigMapperDefinition* Definition, bool bSource,
		const TArray<FString>& Names, bool bIncluded, int64 ExpectedRevision = -1);

	/**
	 * Choose independent fitting or manual blend weights. CombinedExpression is rejected unless at least one
	 * target has multiple co-recorded source candidates, or the current draft selects multiple sources and a target.
	 *
	 * @param Definition The definition being authored.
	 * @param Rule Rule to apply.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo SetRule(URigMapperDefinition* Definition, ERigMapperScriptRule Rule, int64 ExpectedRevision = -1);

	/**
	 * Set manual blend (mixer) weights on source channels, read back as ListChannels(bSource=true).MixerWeight.
	 * Used by the CombinedExpression rule; values are weights, not pose values. Every entry is checked first
	 * (existing source channel, finite weight, no duplicate name); if any is rejected, nothing changes.
	 *
	 * @param Definition The definition being authored.
	 * @param Weights Exact source channel names and weights.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo SetMixerWeights(URigMapperDefinition* Definition,
		const TArray<FRigMapperScriptChannelValue>& Weights, int64 ExpectedRevision = -1);

	/**
	 * Set the mapping name used for the graph nodes a commit generates; read back as GetSession.MappingLabel.
	 *
	 * @param Definition The definition being authored.
	 * @param Label Non-empty name; surrounding whitespace is trimmed.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo SetMappingLabel(URigMapperDefinition* Definition, const FString& Label, int64 ExpectedRevision = -1);

	/**
	 * Sample an Animation Frame rig at a new time without reconfiguring. Examples are kept; channel selections
	 * and mixer weights carry over by name. Replaces curve edits layered on a frozen frame and unfreezes it.
	 *
	 * @param Definition The definition being authored.
	 * @param bSource True for the source rig, false for the target rig.
	 * @param TimeSeconds Finite sample time; clamped to the animation.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo SampleAnimationFrame(URigMapperDefinition* Definition, bool bSource, double TimeSeconds,
		int64 ExpectedRevision = -1);

	/**
	 * Freeze an Animation Frame rig's current frame so its channels can be edited (SetChannelValues, ResetPose).
	 * Examples are kept.
	 *
	 * @param Definition The definition being authored.
	 * @param bSource True for the source rig, false for the target rig.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo FreezeAnimationFrame(URigMapperDefinition* Definition, bool bSource, int64 ExpectedRevision = -1);

	/**
	 * Make the current source and target poses the neutral that examples are measured from. Only before
	 * the first example (StartNewMappingGroup clears them). GetSession.bHasCustomNeutral reports the result.
	 *
	 * @param Definition The definition being authored.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo SetCurrentPoseAsNeutral(URigMapperDefinition* Definition, int64 ExpectedRevision = -1);

	/**
	 * Return both neutrals to the rigs' rest poses. Only before the first example. Live poses are unchanged.
	 *
	 * @param Definition The definition being authored.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo RevertNeutralToRest(URigMapperDefinition* Definition, int64 ExpectedRevision = -1);

	/**
	 * Return a rig's live pose to its neutral values. Examples and the graph are not affected.
	 *
	 * @param Definition The definition being authored.
	 * @param bSource True for the source rig, false for the target rig.
	 * @param bIncludedOnly Reset only included channels.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo ResetPose(URigMapperDefinition* Definition, bool bSource, bool bIncludedOnly = false,
		int64 ExpectedRevision = -1);

	/**
	 * Record selected channels of both rigs, including zeros, as one example. On success clear both
	 * selections for the next example; live poses remain unchanged. Each target is fitted only against
	 * source channels recorded in examples containing that target. Rejected capture keeps selections.
	 *
	 * @param Definition The definition being authored.
	 * @param Label Unique, case-sensitive example name; empty generates the first available "Example N" label.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo AddExample(URigMapperDefinition* Definition, const FString& Label = TEXT(""), int64 ExpectedRevision = -1);

	/**
	 * Replace the named example's selected fitting evidence and complete replay/settings with the current
	 * checked channels and current poses. The label and position are preserved, and selections remain checked.
	 *
	 * @param Definition The definition being authored.
	 * @param Label Exact, case-sensitive name from GetSession.ExampleLabels.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo UpdateExample(URigMapperDefinition* Definition, const FString& Label, int64 ExpectedRevision = -1);

	/**
	 * Rename an example and its paired replay without changing its pose or current selections.
	 * Empty and duplicate labels are rejected (exact-case uniqueness).
	 *
	 * @param Definition The definition being authored.
	 * @param Label Exact, case-sensitive current name from GetSession.ExampleLabels.
	 * @param NewLabel New unique example name.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo RenameExample(URigMapperDefinition* Definition, const FString& Label,
		const FString& NewLabel, int64 ExpectedRevision = -1);

	/**
	 * Remove one example and its replay. Other examples, live poses and selections are unchanged.
	 *
	 * @param Definition The definition being authored.
	 * @param Label Exact, case-sensitive name from GetSession.ExampleLabels.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo RemoveExample(URigMapperDefinition* Definition, const FString& Label, int64 ExpectedRevision = -1);

	/**
	 * Clear both draft channel selections for a new example. Keep live poses and recorded examples.
	 * Keep the reviewed mapping unless falling back from an ineligible manual blend rule.
	 * Use ResetPose separately to return either rig to neutral.
	 *
	 * @param Definition The definition being authored.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo StartNewExample(URigMapperDefinition* Definition, int64 ExpectedRevision = -1);

	/**
	 * Recall an example's exact recorded channel selections and full pose on both rigs. A zero-valued
	 * selected channel stays selected; other channels are deselected. Original provider/frame settings
	 * are restored too. Does not modify the recorded example. Fails unchanged if exact replay is unavailable.
	 *
	 * @param Definition The definition being authored.
	 * @param Label Exact, case-sensitive name from GetSession.ExampleLabels.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo RecallExample(URigMapperDefinition* Definition, const FString& Label, int64 ExpectedRevision = -1);

	/**
	 * Start a new mapping group: reset all source and target channel values to their current neutral and clear examples
	 * and selections. Animation frames are frozen for neutral curve overrides. Rig settings, neutral definitions and
	 * mappings already committed to the graph are kept. If either rig cannot reset, the current group is unchanged.
	 * @param bDiscardExisting Opt in to discarding examples or dirty authoring state (not undoable).
	 *
	 * @param Definition The definition being authored.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo StartNewMappingGroup(URigMapperDefinition* Definition, int64 ExpectedRevision = -1,
		bool bDiscardExisting = false);

	/**
	 * Fit a mapping to the examples and show its result next to the desired target. The graph does not
	 * change; ProposalSummary and Status describe the fit and the largest difference.
	 *
	 * @param Definition The definition being authored.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo ReviewProposal(URigMapperDefinition* Definition, int64 ExpectedRevision = -1);

	/**
	 * The reviewed proposal as structured data: inputs, the features to add (weights, ranges, SDK keys) and
	 * which feature drives each output. Read-only; bHasProposal is true once ReviewProposal built a proposal, even
	 * when its comparison against the target then failed, and false again after any edit invalidates it. Only
	 * bCanCommit says the review succeeded. Pass Revision to CommitProposal so a proposal read here cannot be
	 * committed after the session changed.
	 *
	 * @param Definition The definition being authored.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptProposalInfo GetProposal(URigMapperDefinition* Definition);

	/**
	 * Add the reviewed mapping to the definition's graph as one undo step. Rejected if the graph changed
	 * since review. Does not save the definition asset.
	 *
	 * @param Definition The definition being authored.
	 * @param bReplaceExistingOutputs Replace mappings that already drive the same outputs instead of rejecting.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo CommitProposal(URigMapperDefinition* Definition, bool bReplaceExistingOutputs = false,
		int64 ExpectedRevision = -1);

	/**
	 * Save the authoring session (rigs, poses, examples) to a JSON file. Unrelated to saving the definition.
	 *
	 * @param Definition The definition being authored.
	 * @param Filename Destination .json path.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Execute"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo SaveSession(URigMapperDefinition* Definition, const FString& Filename);

	/**
	 * Replace the session with one saved by SaveSession or the Pose Pairs tab for this definition.
	 * @param bDiscardExisting Opt in to replacing dirty authoring state (not undoable).
	 *
	 * @param Definition The definition being authored.
	 * @param Filename Session .json path.
	 * @param ExpectedRevision Revision last read, or -1 to skip the check.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAuthoring")
	UE_API FRigMapperScriptSessionInfo LoadSession(URigMapperDefinition* Definition, const FString& Filename, int64 ExpectedRevision = -1,
		bool bDiscardExisting = false);

	/**
	 * End a session that no definition editor is showing, discarding unsaved authoring state and freeing
	 * its preview rigs. Returns false, changing nothing, while the definition editor is open.
	 *
	 * @param Definition The definition whose session to end.
	 * @param bDiscardExisting Opt in to discarding dirty authoring state. Closing is not undoable.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Execute"), Category = "RigMapperAuthoring")
	UE_API bool CloseSession(URigMapperDefinition* Definition, bool bDiscardExisting = false);

private:
	TSharedPtr<FRigMapperPoseAuthoringViewModel> FindSession(const URigMapperDefinition* InDefinition) const;
	void PruneSessions();
	FRigMapperScriptSessionInfo MakeSessionInfo(URigMapperDefinition* InDefinition, const FRigMapperPoseAuthoringViewModel& InSession) const;
	/**
	 * Shared preamble of writes: find an already-open session, then check the expected revision
	 * (-1 skips it). On failure raises the script error, fills OutFailure and returns null.
	 */
	TSharedPtr<FRigMapperPoseAuthoringViewModel> AcquireSession(URigMapperDefinition* InDefinition, int64 InExpectedRevision,
		FRigMapperScriptSessionInfo& OutFailure);
	/** Rejects destructive replacement unless explicitly allowed, without modifying session state. */
	bool CheckDiscard(URigMapperDefinition* InDefinition, const FRigMapperPoseAuthoringViewModel& InSession,
		bool bWouldDiscard, bool bDiscardExisting, FRigMapperScriptSessionInfo& OutFailure) const;
	/** Shared tail of write calls: raises the session's status as a script error when the call failed. */
	FRigMapperScriptSessionInfo FinishWrite(URigMapperDefinition* InDefinition, const FRigMapperPoseAuthoringViewModel& InSession,
		bool bSucceeded) const;
	/** Fails a write with InError without changing the session; raises the script error. */
	FRigMapperScriptSessionInfo FailWrite(URigMapperDefinition* InDefinition, const FRigMapperPoseAuthoringViewModel& InSession,
		const FString& InError) const;
	/** Index of the example with this exact, case-sensitive label, or INDEX_NONE. */
	static int32 FindExampleIndex(const FRigMapperPoseAuthoringViewModel& InSession, const FString& InLabel);

	using FSessionMap = TMap<TObjectKey<URigMapperDefinition>, TSharedPtr<FRigMapperPoseAuthoringViewModel>>;
	FSessionMap Sessions;
	FDelegateHandle GarbageCollectCompleteHandle;
};

#undef UE_API
