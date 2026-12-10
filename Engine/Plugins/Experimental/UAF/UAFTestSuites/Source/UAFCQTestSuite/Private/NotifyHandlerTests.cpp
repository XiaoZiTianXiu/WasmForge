// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"
#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNextRigVMFunctionData.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "AnimNode/RigUnit_UAFGetNotifyValueBundle.h"
#include "RigVMCore/RigVMStruct.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFTwoWayBlendNode.h"
#include "UAF/AnimNodes/UAFBlendByBoolNode.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimTypes.h"
#include "Animation/MirrorDataTable.h"
#include "AnimNodes/UAFMirrorNode.h"
#include "UAF/AnimNodes/UAFBlendSpacePlayerNode.h"
#include "Animation/BlendSpace.h"
#include "Animation/BlendSpace1D.h"
#include "BlendSpaceController.h"
#include "BlendSpaceScriptingLibrary.h"
#include "Animation/AnimData/AnimDataModel.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Features/IModularFeatures.h"
#include "GameplayTagsManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "UObject/StructOnScope.h"
#include "Misc/ConfigCacheIni.h"
#include "Modules/ModuleManager.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "Component/AnimNextComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "Graph/RigUnit_UAFWriteSystemOutput.h"
#include "Graph/RigVMDispatch_GetUAFLabelValue.h"
#include "ISystemOutputAdapter.h"
#include "Module/ModuleTaskContext.h"
#include "Module/UAFAbstractSkeletonBindingComponent.h"
#include "Entries/AnimNextEventGraphEntry.h"
#include "Entries/AnimNextVariableEntry.h"
#include "AnimNextTest.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/UAFNotifyDispatcherComponent.h"
#include "Module/SystemReference.h"
#include "Variables/UAFInputVariableContext.h"
#include "Module/UAFSystemAssetData.h"
#include "Notify/UAFNotifyPayload.h"
#include "Notify/RigUnit_HandleNotifyEvents.h"
#include "Notify/RigVMTrait_UAFNotifyParameters.h"
#include "Notifies/UAFSetVariableNotifyState.h"
#include "Notify/UAFAnimNotify.h"
#include "Notify/UAFNotifyHandler.h"
#include "Notify/UAFNotifyHandlerFactory.h"
#include "Notify/UAFNotifyHandler_EditorData.h"
#include "NotifyHandlerTestTypes.h"
#include "UAF/AnimNodes/UAFNotifyInjectionSiteAnimNode.h"
#include "Animation/AnimComposite.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFCompositePlayerNode.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UAF/AnimOps/UAFInjectionSiteScopeAnimOps.h"
#include "UAF/Notify/UAFNotifyAssetInfo.h"
#include "UAF/Notify/UAFNotifyInjectionUtils.h"
#include "UObject/ObjectSaveContext.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimOps/UAFAppendNotifiesAnimOp.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "UAF/AnimOps/UAFSkipAnimOp.h"
#include "Tests/EnsureScope.h"
#include "UObject/StrongObjectPtr.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonUtils.h"
#include "Param/ParamType.h"
#include "ReferenceSkeleton.h"
#include "RigVMCore/RigVM.h"
#include "RigVMCore/RigVMRegistry.h"
#include "RigVMFunctions/Math/RigVMFunction_MathFloat.h"
#include "RigVMFunctions/RigVMDispatch_Print.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/Nodes/RigVMFunctionReferenceNode.h"
#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "Script/UAFAssetContextData.h"
#include "Script/UAFRigVMComponent.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "UAFAssetInstance.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextFieldPath.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/RigVMDispatch_GetObjectProperty.h"
#include "Variables/UAFInstanceVariableData.h"

// Test injection site tag, registered lazily through the manager since native-tag statics require a Runtime module
static FGameplayTag GetUAFTestInjectionSiteTag()
{
	static const FGameplayTag Tag = UGameplayTagsManager::Get().AddNativeGameplayTag(TEXT("UAF.Test.InjectionSite"));
	return Tag;
}

// A second site tag, for a request that names a tag no site under test has.
static FGameplayTag GetUAFTestOtherInjectionSiteTag()
{
	static const FGameplayTag Tag = UGameplayTagsManager::Get().AddNativeGameplayTag(TEXT("UAF.Test.InjectionSite.Other"));
	return Tag;
}

// The injection site that Node is, found through its push AnimOp, or nullptr. A site with no base has no push and is not found.
static const UE::UAF::FUAFNotifyInjectionSiteAnimNode* AsInjectionSite(const UE::UAF::FUAFAnimNode* Node)
{
	const UE::UAF::FUAFAnimOp* PreAnimOp = Node != nullptr ? Node->GetPreAnimOp() : nullptr;
	if (PreAnimOp != nullptr && PreAnimOp->GetStruct() == UE::UAF::FUAFPushInjectionSiteAnimOp::StaticStruct())
	{
		return static_cast<const UE::UAF::FUAFPushInjectionSiteAnimOp*>(PreAnimOp)->GetInjectionSite();
	}
	return nullptr;
}

// Scoped silencer for deliberately provoked ensures, reporting is skipped but the failed ensure still returns false
struct FScopedEnsureSilencer
{
	FScopedEnsureSilencer()
	{
		bHadValue = GConfig->GetFloat(TEXT("Core.System"), TEXT("HandleEnsurePercent"), PreviousPercent, GEngineIni);
		GConfig->SetFloat(TEXT("Core.System"), TEXT("HandleEnsurePercent"), 0.0f, GEngineIni);
		FPlatformMisc::UpdateHotfixableEnsureSettings();
	}

	~FScopedEnsureSilencer()
	{
		if (bHadValue)
		{
			GConfig->SetFloat(TEXT("Core.System"), TEXT("HandleEnsurePercent"), PreviousPercent, GEngineIni);
			FPlatformMisc::UpdateHotfixableEnsureSettings();
		}
		else
		{
			// UpdateHotfixableEnsureSettings keeps the last chance when the key is missing, so the default is applied
			// before the key is removed. Otherwise every later ensure in the process would stay silent.
			GConfig->SetFloat(TEXT("Core.System"), TEXT("HandleEnsurePercent"), 100.0f, GEngineIni);
			FPlatformMisc::UpdateHotfixableEnsureSettings();
			GConfig->RemoveKey(TEXT("Core.System"), TEXT("HandleEnsurePercent"), GEngineIni);
		}
	}

	float PreviousPercent = 100.0f;
	bool bHadValue = false;
};

// Lets every ensure fire again. Goes through the console command because the ResetEnsureState function is not
// available in every stream that this file is merged to.
static void ResetEnsureStateForTest()
{
	IConsoleObject* ConsoleObject = IConsoleManager::Get().FindConsoleObject(TEXT("core.ResetEnsureState"));
	if (IConsoleCommand* ResetCommand = ConsoleObject ? ConsoleObject->AsCommand() : nullptr)
	{
		ResetCommand->Execute(TArray<FString>(), nullptr, *GLog);
	}
}

// CQTest suite for the UAF Notify Handler feature. Index of tests and why each exists.
//
// Animation.UAF.NotifyHandler.Runtime (FUAFNotifyHandlerRuntimeTests)
//   Direct CallEventByName dispatch in isolation (no anim graph), exercising the VM bind/execute path.
//   - Dispatch_HandlerWritesSharedVariable_OutputMatches: a handler event writes a host SV and the host reads the value back.
//   - Dispatch_HandlerReadsInputWritesOutput_TwoStates: a handler reads an input SV and writes an output SV across two input states.
//
// Animation.UAF.NotifyHandler.Pipeline (FUAFNotifyHandlerPipelineTests)
//   End-to-end through a real Run Anim Node: eval -> notify collection -> dispatcher -> handler, plus filtering / params / labels.
//   - Validate_TransitionTarget_FirstWindowNotify_ProducedWithWeight: a transition target's first-window point notify is produced once the transition starts, at a meaningful blend weight.
//   - Validate_TransitionTarget_FirstWindowStateNotify_BeginsOnActivationTick: a transition target's span notify Begins on the first post-toggle tick (no first-eval gap).
//   - Filter_StateNotify_BelowTriggerWeightThreshold_Suppressed: a state span below its TriggerWeightThreshold dispatches nothing (Begin/Tick/End stay 0).
//   - EndToEnd_HandlerCopiesInputToOutput_TwoStates: baseline pipeline - a RigVM handler copies input SV to output SV across two states.
//   - EndToEnd_NativeCppHandler_HandleNotifyInvoked: a native C++ handler CDO fires HandleNotify directly for a point notify (no RigVM).
//   - EndToEnd_NativeBoneLabel_TransformsResolveDistinct: a native handler resolves two bone labels off the live evaluated pose and the transforms differ.
//   - EndToEnd_StateNotify_FiresInsideRunNode_AndReadsBoneLabel: a state notify reads a bone label off the live pose in HandleNotifyTick, proving it ran inside the run node's inline drain.
//   - EndToEnd_OutputPoseLabelRead_TransformsResolveDistinct: bone labels resolved off the RETAINED output pose (GetCurrentPose) - the read a fire-and-forget effect uses to follow a bone after the tick.
//   - EndToEnd_GetUAFLabelValueDispatch_ResolvesBoneTransform: the GetUAFLabelValue RigVM dispatch (explicit-source) resolves a bone transform and matches a direct GetCurrentPose resolve.
//   - EndToEnd_GetUAFLabelValueDispatch_ResolvesBoneTransform_FromHandler: same dispatch driven from inside a handler graph off the live-pose value bundle.
//   - EndToEnd_MultipleSVs_HandlersAcrossBundles_TwoStates: handlers read/write across multiple (incl. non-contiguous) SV bundles - exercises bundle-bound offset math; outputs seeded opposite so each must fire and hit the right offset.
//   - EndToEnd_PerInstanceParameterValues_TwoInstancesWithDifferentFlags: two point instances with different per-instance flag values each deliver their own value to the handler.
//   - EndToEnd_PerInstanceParameterValues_StateNotify_Tick: state-notify analogue - the per-fire instance is delivered via Payload.NotifyInstance to HandleNotifyTick.
//   - EndToEnd_DirectEventOutputWire_PayloadNotifyStartTime: a direct wire from the event node's Payload.NotifyStartTime output sub-pin into a downstream node compiles and the value flows.
//   - EndToEnd_TraitHostNotifyParameters_TwoInstancesWithDifferentFlags: per-instance parameter pins emitted on the event node via the NotifyParameters trait deliver each instance's value.
//   - EndToEnd_TraitHostNotifyParameters_PrintNode_Compiles: wiring a trait param pin into a Print node (data + exec) compiles cleanly without an AST cycle.
//   - OrderDependentCycleWarning_ExecFirst_ReprosFalseCycle: documents that wiring an exec link before the data links trips a false-positive cycle warning (no real cycle).
//   - OrderDependentCycleWarning_DataFirst_Workaround: the data-links-first ordering that reaches the same graph without tripping the false cycle warning.
//   - Filter_Grouping_FireAllVsHighestWeight: FireAll dispatches every same-class notify in a drain; HighestWeight collapses the group to one winner.
//   - Filter_HighestWeight_PicksHeavierBlendedSource: HighestWeight selects by real per-source blend weight (a 0.7/0.3 blend dispatches the 0.7 source).
//   - Filter_StateNotify_HighestWeight_PicksBlendingOutSource: for state notifies, HighestWeight picks the heavier blending-OUT source (opposite of MRA).
//   - Filter_StateNotify_MostRecentlyActive_PicksBlendingInTarget: MostRecentlyActive picks the blending-IN target over the blending-out source.
//   - Filter_Debounce_TapDance_SameSequenceAllFire: repeated same-class notifies on the SAME sequence within the window all fire (same-anim exception resets the window).
//   - Filter_Debounce_CrossSequence_BlocksDifferentAnim: a same-class notify on a DIFFERENT sequence within the window is suppressed.
//   - Filter_Debounce_MRA_CrossSequence_BlocksDifferentAnim: same as above for the DebounceMostRecentlyActive combo mode.
//   - Filter_StateSwitch_Continue_NoBeginEndChurn: Continue switch behavior keeps one logical span across a winner switch (Begin 1 / End 0, Tick advances).
//   - Filter_StateSwitch_EndThenBegin_HandsOffLifecycle: EndThenBegin switch behavior ends the outgoing winner and begins the incoming one (Begin 2 / End 1).
//   - EndToEnd_NotifiesFireInlinePerRunNode_NotQueued: notifies dispatch inline at end of each RunAnimNode Execute, not batched at end-of-tick (inline gives (1,2,1), a queued impl gives (1,1,1)).
//
// Animation.UAF.NotifyHandler.Immediate (FUAFImmediateNotifyTests)
//   Immediate notifies: dispatched at begin execution from the predicted look-ahead, so writes are observable by anything updating that frame, including logic running before the animation.
//   - ImmediateSetVariable_WriteAndRestoreObservableAtFrameTop: the production Set Variable notify writes at span begin and restores the asset default at span end, observed by a graph copy that runs before the run node each frame.
//   - ImmediateSpanLifecycle_SingleBeginTickEnd: an immediate span dispatches exactly one Begin and one End (plus per-frame Ticks), proving the begin-execution path fires and the inline / end-of-frame paths never double-dispatch it.
//   - SpawnModifier_NamedSite_SpawnsUpdatesAndPrunes: a spawn-modifier notify injects a test modifier at a named injection site for the span duration; the node updates and evaluates while active and is destroyed after the span ends.
//   - SpawnModifier_CrossFade_EachSiteGetsItsOwnTreesModifier: two sites with one tag, each over a sequence with a spawn-modifier notify, under one blend; each modifier lands in the site of its own sequence.
//     Two players of one asset share a span, so this holds for distinct assets only.
//   - SpawnModifier_UntaggedNotify_SpawnsAtImplicitSite: an untagged spawn-modifier notify on a bare sequence player spawns at the implicit
//     site created with the player, updates below it, and is pruned.
//   - SpawnModifier_TwoUntaggedNotifies_ShareTheImplicitSite: two untagged spawn states on one sequence both spawn at the one implicit site
//     and both despawn.
//   - SpawnModifier_UntaggedNotifyUnderAuthoredSite_StaysAtImplicitSite: under an authored site, tagged or with the empty tag, an untagged
//     spawn still lands in the player's own implicit site.
//   - SpawnModifier_TaggedAndUntaggedNotifies_EachGoToTheirSite: on one sequence under an authored tagged site, the tagged spawn lands in
//     the authored site and the untagged one in the implicit site.
//   - SpawnModifier_UntaggedNotifyWithNoImplicitSite_IsDroppedWithEnsure: an untagged spawn notify from a player made directly, which no
//     implicit site encloses, is dropped by the handler with an ensure and spawns nothing.
//   - PoseAttribute_Component_AddRules: identical GetOrAdd requests coalesce onto one refcounted entry; Add duplicates and GetOrAdd param mismatches ensure and are rejected with the first request keeping the name.
//   - PoseAttribute_SequencePlayer_FulfillsRequests: a sequence player fulfills scoped root-motion/bone (label-resolved) requests into the bundle's unbound maps; an unknown curve request is skipped.
//   - PoseAttribute_BoneRequest_RelativeToCurrentRootFrame: bone results are anchored in the source's current root-motion frame - root travel before the request (a window starting mid-sequence) never leaks into the value.
//   - PoseAttribute_MLSimProducer_FulfillsAnalytic: a synthetic source (ML stand-in) fulfills all three request types with exact closed-form values through an intermediate modifier.
//   - PoseAttribute_Blend50_BlendsAndCarriesResults: request results blend through a two-way blend when both sides fulfill; one-sided results carry through unchanged.
//
// Animation.UAF.NotifyHandler.InjectionSite (FUAFNotifyInjectionSiteTests)
//   The notify injection site node on its own: spawn and despawn requests are queued on the dispatcher directly, and the graph is only updated.
//   The site and its requests carry the test tag, because an authored site with no tag takes no request at all.
//   - Spawn_PutsTheModifierBetweenTheSiteAndTheBase: an opted-in modifier takes the base as its child, under the container that keeps its desc.
//   - Spawn_StacksWithTheNewestOnTop: a later spawn goes above the earlier ones.
//   - Despawn_RemovesOnlyThatModifier: a despawn from the middle, the top and the bottom of the chain leaves the rest in place.
//   - Despawn_ModifierReadsItsDescUntilDestroyed: the desc outlives a despawned modifier, which the update context destroys later.
//   - Destroy_KeepsDescsAndDropsQueuedDespawns: a site that dies with live modifiers keeps their descs to the end and removes their queued despawns.
//   - Refuse_DescThatDidNotOptIn: a plain modifier desc, here a modifier tree, is refused and the site keeps its base.
//   - Refuse_InjectedDescThatMakesAModifierTree / HidesTheChainUnderANonModifier / ReturnsANonModifier / IgnoresTheChild / MakesNoNode: a shim that breaks its contract is refused, and the site takes its chain back from any node the shim made.
//   - Refuse_RefusedAndValidRequestsInOneUpdate: a refused request between two valid ones leaves both valid modifiers in the chain.
//   - Base_ThatMakesNoNodeSpawnsNothing: with no base, the site gives the null pose and leaves the request queued.
//   - Claim_RequestAimedAtAnotherSiteIsLeft: a request aimed at another site stays queued, one aimed at this site is claimed.
//   - Claim_AimedRequestForAnotherTagIsNotClaimed: a request aimed at this site for a tag it does not have stays queued.
//   - Destroy_UntargetsTheSpawnsAimedAtTheSite: a dying site keeps the queued spawns aimed at it, without their target and marked so no site claims them, and leaves the untargeted ones and those aimed at another site.
//   - Destroy_AnotherGraphDoesNotClaimTheSpawnsAimedAtTheSite: a spawn aimed at a dying site is not claimed by a site with the same tag in another graph of the module, and its span end cancels it.
//   - Destroy_SpanEndAfterTheSiteDiesLeavesNoDespawn: a site dies before it claims a spawn aimed at it; the span end cancels the request and queues no despawn.
//
// Animation.UAF.NotifyHandler.InjectionSiteScope (FUAFNotifyInjectionSiteScopeTests)
//   Which injection site the notifies of a graph carry: the graph is updated, then only its notifies are evaluated.
//   - Scope_EntriesCarryTheirSite: current and predicted notifies made under a site carry it; a sibling and the parent's own AnimOp carry none.
//   - Scope_NestedSites_InnerRestoresOuter: notifies under an inner site carry it; a later sibling of the inner site carries the outer site again.
//   - Scope_SkippedSubtreeKeepsOuterScope: a skip over a whole site drops its notifies and leaves later AnimOps in the enclosing scope.
//   - Scope_AppendedNotifiesCarryTheirSite: notifies appended by FUAFAppendNotifiesAnimOp, as montages do, carry the site around them; earlier notifies keep theirs.
//   - Scope_SequencePlayerNotifiesCarryTheirSite: the current and predicted notifies of a real sequence player under a site carry it.
//   - Resolve_NestedSiteWithAnotherTag_FindsTheEnclosingSiteWithTheTag: from an inner site, FindSiteWithTag gives the outer site with the tag, which claims a request aimed at it on the next update; another site with the tag does not.
//     The inner authored site has no tag, and the empty tag finds no authored site.
//
// Animation.UAF.NotifyHandler.ImplicitSite (FUAFImplicitInjectionSiteTests)
//   The implicit site created with a player, how an untagged request finds and reaches it, and the asset info that decides when it exists.
//   - Create_PlayerWithoutSpawnNotifiesIsNotWrapped / PlayerWithUntaggedSpawnNotifyIsWrapped: MakeAnimNode wraps a player, from a desc or the
//     asset factory, only when its asset carries the flag; the site is a modifier that interface searches pass through.
//   - Create_AuthoredSiteOverPlayerKeepsTheImplicitSiteBetween: an authored site over such a player holds the implicit site, which holds the player.
//   - Create_CompositeWithFlaggedSegmentIsWrapped: a composite is wrapped when a segment sequence carries the flag.
//   - Create_WrapperDescDoesNotDoubleWrap / NodeOptInWithoutAssetIsWrapped / DirectConstructionIsNotWrapped: a modifier over a player gets one site,
//     a node type that decides for itself is wrapped on its word, and a node made without MakeAnimNode gets none.
//   - Create_ModifierJoinsTheNodeBundle: a modifier created with a player inside a node bundle goes inside the player's site, and stays
//     above it with no scope. A modifier spawned at the site then runs after it, and leaves the chain as it was.
//   - Create_BlendSpaceSampleModifierGoesInsideTheSampleSite: a mirror made over a blend space in one bundle goes over each sample,
//     inside the site of that sample, and leaves the top of the chain.
//   - Create_MirrorLeavesOnlyForTheBlendSpaceItIsOver: a mirror stays over a graph that has a blend space deeper in it, and a mirror
//     desc with an Input makes its sample mirrors without one.
//   - Scope_UntaggedNotifiesCarryTheImplicitSite: the notifies of a wrapped player carry its implicit site, those of a bare player carry none.
//   - Resolve_ImplicitSiteTakesTheEmptyTagAndTheAuthoredSiteTheTaggedOne: under an authored site, the empty tag resolves to the implicit site
//     and the authored tag skips past it; the authored site never answers the empty tag.
//   - Claim_ImplicitSiteClaimsOnlyUntaggedRequestsAimedAtIt / AuthoredSiteNeverClaimsAnUntaggedRequest: the claim rule for both kinds of site.
//   - Metadata_NoAssetInfoMeansNoSite / UpdateAddsAndRemovesTheInfo / CompositeReadsSegmentFlags / MontageReadsTheSequencesItPlays /
//     NonSequenceAssetIsFalse: the runtime reads only
//     the UUAFNotifyAssetInfo flag, the writer is the one scan, a composite also reads its segments, other asset types never need a site.
//   - EditorSync_PlacementRecords / ScriptedAddRecords / NotifyRemovalRecords / TagEditRecords / UndoRecords: every editor path that adds or
//     changes a spawn state writes the flag at once, without a save.

namespace UE::UAF::Tests
{

// Fixture giving tests friend access to FUAFAssetInstance + FUAFInstanceVariableData for
// programmatic bind / read / write of variable state.
struct FUAFNotifyHandlerTestFixture
{
	// Factory path — compiled asset with the four auto-injected event nodes
	// (HandleNotify + HandleNotifyBegin/Tick/End). For event-graph + FunctionData tests.
	static UUAFNotifyHandler* CreateFactoryHandlerAsset()
	{
		return CastChecked<UUAFNotifyHandler>(
			UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFNotifyHandlerFactory>(GetTransientPackage()),
				UUAFNotifyHandler::StaticClass()));
	}

	// Preps an instance against the asset and ensures the FUAFRigVMComponent is bound (VM + execution context).
	static void InitInstanceFromAsset(FUAFAssetInstance& InInstance, const UUAFRigVMAsset* InAsset)
	{
		InInstance.Asset = InAsset;
		InInstance.InitializeVariables();
		InInstance.CopyDefaultComponents();
		InInstance.BindDefaultComponents();
		[[maybe_unused]] FUAFRigVMComponent& RigVMComponent = InInstance.GetOrAddComponent<FUAFRigVMComponent>();
	}

	static bool SetBool(FUAFAssetInstance& InInstance, FName InVarName, const UObject* InAsset, bool InValue)
	{
		FAnimNextVariableReference Ref = FAnimNextVariableReference::FromName(InVarName, InAsset);
		uint8 Value = InValue ? 1 : 0;
		const EPropertyBagResult R = InInstance.Variables.SetVariable(Ref, FAnimNextParamType::GetType<bool>(), TConstArrayView<uint8>(&Value, sizeof(Value)));
		return R == EPropertyBagResult::Success;
	}

	static bool GetBool(const FUAFAssetInstance& InInstance, FName InVarName, const UObject* InAsset)
	{
		FAnimNextVariableReference Ref = FAnimNextVariableReference::FromName(InVarName, InAsset);
		uint8 Buf = 0;
		const EPropertyBagResult R = InInstance.Variables.GetVariable(Ref, FAnimNextParamType::GetType<bool>(), TArrayView<uint8>(&Buf, sizeof(Buf)));
		return R == EPropertyBagResult::Success && Buf != 0;
	}
};

} // namespace UE::UAF::Tests


// Runtime dispatch end-to-end: build a handler asset, optionally wire SV read/write into the
// HandleNotify event graph, then CallEventByName to dispatch (chain walk → bundle-bound entry → ExecuteVM).

namespace UE::UAF::Tests::NotifyHandler
{
	// Locates the auto-injected EventGraph entry on a factory-created handler.
	static UAnimNextEventGraphEntry* FindEventGraphEntry(UUAFNotifyHandler* InHandler)
	{
		UUAFRigVMAssetEntry* Entry = UAFTestsUtilities::FindEntryByName(InHandler, FName(TEXT("EventGraph")));
		return Cast<UAnimNextEventGraphEntry>(Entry);
	}

	// Returns the contained RigVM graph via the public IUAFRigVMGraphInterface accessor.
	static URigVMGraph* GetGraphFromEntry(UAnimNextEventGraphEntry* InEntry)
	{
		if (InEntry == nullptr)
		{
			return nullptr;
		}
		IUAFRigVMGraphInterface* GraphInterface = static_cast<IUAFRigVMGraphInterface*>(InEntry);
		return GraphInterface->GetRigVMGraph();
	}

	// Locates the FRigUnit_HandleNotify event node inside the given graph (the one the factory injected).
	static URigVMUnitNode* FindHandleNotifyEventNode(URigVMGraph* InGraph)
	{
		if (InGraph == nullptr)
		{
			return nullptr;
		}
		for (URigVMNode* Node : InGraph->GetNodes())
		{
			if (URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node))
			{
				if (UnitNode->GetScriptStruct() == FRigUnit_HandleNotify::StaticStruct())
				{
					return UnitNode;
				}
			}
		}
		return nullptr;
	}

	// Adds a Set-Variable node to the contained graph.
	static URigVMVariableNode* AddVariableSetterNode(UUAFRigVMAsset* InAsset, URigVMGraph* InGraph, FName InVariableName, const FString& InCPPType, const FString& InDefaultValue = FString())
	{
		if (!InAsset || !InGraph)
		{
			return nullptr;
		}
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset);
		URigVMController* Controller = CastChecked<IRigVMClientHost>(EditorData)->GetController(InGraph);
		return Controller->AddVariableNode(InVariableName, InCPPType, /*InCPPTypeObject=*/ nullptr, /*bIsGetter=*/ false, InDefaultValue, FVector2D::ZeroVector, FString(), /*bSetupUndoRedo=*/ true);
	}
}

TEST_CLASS(FUAFNotifyHandlerRuntimeTests, "Animation.UAF.NotifyHandler.Runtime")
{
	TEST_METHOD(Dispatch_HandlerWritesSharedVariable_OutputMatches)
	{
		TestCommandBuilder
			.Do(TEXT("Handler writes Output=true via Set-Variable in HandleNotify; verify Output==true after dispatch"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;

				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));

				UAnimNextVariableEntry* OutputVar = UAFTestsUtilities::AddVariable(Handler, FAnimNextParamType::GetType<bool>(), TEXT("Output"), TEXT("False"));
				ASSERT_THAT(IsNotNull(OutputVar));

				UAnimNextEventGraphEntry* EventGraphEntry = FindEventGraphEntry(Handler);
				ASSERT_THAT(IsNotNull(EventGraphEntry));
				URigVMGraph* EventGraph = GetGraphFromEntry(EventGraphEntry);
				ASSERT_THAT(IsNotNull(EventGraph));

				URigVMUnitNode* HandleNotifyNode = FindHandleNotifyEventNode(EventGraph);
				ASSERT_THAT(IsNotNull(HandleNotifyNode));

				URigVMVariableNode* SetOutputNode = AddVariableSetterNode(Handler, EventGraph, TEXT("Output"), TEXT("bool"), TEXT("True"));
				ASSERT_THAT(IsNotNull(SetOutputNode));

				const FString FromPin = HandleNotifyNode->GetName() + TEXT(".ExecuteContext");
				const FString ToPin = SetOutputNode->GetName() + TEXT(".ExecuteContext");
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, EventGraph, FromPin, ToPin)));

				UUAFRigVMAssetLibrary::RecompileVM(Handler);

				FUAFAssetInstance Instance;
				FUAFNotifyHandlerTestFixture::InitInstanceFromAsset(Instance, Handler);

				ASSERT_THAT(IsFalse(FUAFNotifyHandlerTestFixture::GetBool(Instance, TEXT("Output"), Handler)));

				FUAFRigVMComponent& Script = Instance.GetOrAddComponent<FUAFRigVMComponent>();
				FUAFAssetContextData ContextData(Instance, FRigUnit_HandleNotify::EventName.Resolve(), 0.0f);
				ContextData.SetOwnerAsset(Handler);
				Script.CallEventByName(ContextData);

				ASSERT_THAT(IsTrue(FUAFNotifyHandlerTestFixture::GetBool(Instance, TEXT("Output"), Handler)));
			});
	}

	TEST_METHOD(Dispatch_HandlerReadsInputWritesOutput_TwoStates)
	{
		TestCommandBuilder
			.Do(TEXT("Handler copies Input SV → Output SV; verify both Input=true and Input=false produce matching Output"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;

				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));

				UAFTestsUtilities::AddVariable(Handler, FAnimNextParamType::GetType<bool>(), TEXT("Input"),  TEXT("False"));
				UAFTestsUtilities::AddVariable(Handler, FAnimNextParamType::GetType<bool>(), TEXT("Output"), TEXT("False"));

				UAnimNextEventGraphEntry* EventGraphEntry = FindEventGraphEntry(Handler);
				ASSERT_THAT(IsNotNull(EventGraphEntry));
				URigVMGraph* EventGraph = GetGraphFromEntry(EventGraphEntry);
				ASSERT_THAT(IsNotNull(EventGraph));

				URigVMUnitNode* HandleNotifyNode = FindHandleNotifyEventNode(EventGraph);
				ASSERT_THAT(IsNotNull(HandleNotifyNode));

				URigVMVariableNode* GetInputNode = UAFTestsUtilities::AddVariableGetterNode(Handler, EventGraph, TEXT("Input"), TEXT("bool"));
				ASSERT_THAT(IsNotNull(GetInputNode));

				URigVMVariableNode* SetOutputNode = AddVariableSetterNode(Handler, EventGraph, TEXT("Output"), TEXT("bool"));
				ASSERT_THAT(IsNotNull(SetOutputNode));

				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, EventGraph,
					HandleNotifyNode->GetName() + TEXT(".ExecuteContext"),
					SetOutputNode->GetName() + TEXT(".ExecuteContext"))));

				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, EventGraph,
					GetInputNode->GetName() + TEXT(".Value"),
					SetOutputNode->GetName() + TEXT(".Value"))));

				UUAFRigVMAssetLibrary::RecompileVM(Handler);

				FUAFAssetInstance Instance;
				FUAFNotifyHandlerTestFixture::InitInstanceFromAsset(Instance, Handler);

				FUAFRigVMComponent& Script = Instance.GetOrAddComponent<FUAFRigVMComponent>();

				// Input=true → Output true.
				ASSERT_THAT(IsTrue(FUAFNotifyHandlerTestFixture::SetBool(Instance, TEXT("Input"), Handler, true)));
				{
					FUAFAssetContextData ContextData(Instance, FRigUnit_HandleNotify::EventName.Resolve(), 0.0f);
					ContextData.SetOwnerAsset(Handler);
					Script.CallEventByName(ContextData);
				}
				ASSERT_THAT(IsTrue(FUAFNotifyHandlerTestFixture::GetBool(Instance, TEXT("Output"), Handler)));

				// Input=false → Output false.
				ASSERT_THAT(IsTrue(FUAFNotifyHandlerTestFixture::SetBool(Instance, TEXT("Input"), Handler, false)));
				{
					FUAFAssetContextData ContextData(Instance, FRigUnit_HandleNotify::EventName.Resolve(), 0.0f);
					ContextData.SetOwnerAsset(Handler);
					Script.CallEventByName(ContextData);
				}
				ASSERT_THAT(IsFalse(FUAFNotifyHandlerTestFixture::GetBool(Instance, TEXT("Output"), Handler)));
			});
	}
};

// End-to-end pipeline: a complete UAF system plays an animation with a UAF notify; the full path runs
// (anim eval → notify queue → dispatcher drain → handler CallEventByName → handler RigVM reads/writes SVs).

namespace UE::UAF::Tests::NotifyHandler::Pipeline
{
	// Minimal ISystemOutputAdapter feeding the system a SkeletalMesh so FUAFSystemOutputComponent can
	// populate its RefPose. Without a bound adapter, RunAnimNode_v2::Execute bails before evaluating the
	// anim graph (and before firing any notifies).
	struct FStubOutputAdapter : public UE::UAF::ISystemOutputAdapter
	{
		USkeletalMesh* SkeletalMesh = nullptr;

		virtual FInputData GetInputData() const override
		{
			return FInputData(SkeletalMesh, /*LOD=*/0);
		}
		virtual void SignalOutputWritten(const UE::UAF::FModuleTaskContext& /*InContext*/) override {}
		virtual void SignalOutputFinalized(const UE::UAF::FModuleTaskContext& /*InContext*/) override {}
	};

	// Loads the engine's stock SkeletalCube — has real LOD render data, so RefPose generation yields a
	// non-empty bone set and anim eval survives ConvertBones (a synthetic transient mesh has no LODRenderData).
	static USkeletalMesh* LoadEngineSkeletalCube()
	{
		return LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	}

	// Creates a transient UAnimSequence on the supplied skeleton with the requested duration/fps.
	static UAnimSequence* CreateTransientAnimSequence(USkeleton* InSkeleton, float InDurationSeconds, int32 InFps)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(InSkeleton);

		const FFrameRate FrameRate(InFps, 1);
		const int32 NumFrames = FMath::Max(1, FMath::CeilToInt(InDurationSeconds * InFps));
		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFNotifyPipelineTest", "InitSequence", "InitSequence"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FrameRate, false);
		Controller.SetNumberOfFrames(NumFrames, false);
		Controller.CloseBracket(false);
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	// Creates a transient sequence whose root bone travels linearly at InRootVelocity from time zero, with root motion enabled.
	static UAnimSequence* CreateTransientRootMotionAnimSequence(USkeleton* InSkeleton, float InDurationSeconds, int32 InFps, const FVector& InRootVelocity)
	{
		// The default sequencer-backed data model evaluates hand-authored transient sequences as reference pose (only real imports set up its FKControlRig track).
		// Suspending the model-class features makes new sequences fall back to the legacy direct-track model, whose authored keys evaluate and compress correctly.
		struct FScopedLegacyAnimDataModel final
		{
			TArray<UE::Anim::DataModel::IAnimationDataModels*> SuspendedFeatures;

			FScopedLegacyAnimDataModel()
			{
				IModularFeatures& Features = IModularFeatures::Get();
				const FName FeatureName = UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName();
				SuspendedFeatures = Features.GetModularFeatureImplementations<UE::Anim::DataModel::IAnimationDataModels>(FeatureName);
				for (UE::Anim::DataModel::IAnimationDataModels* Feature : SuspendedFeatures)
				{
					Features.UnregisterModularFeature(FeatureName, Feature);
				}
			}
			~FScopedLegacyAnimDataModel()
			{
				IModularFeatures& Features = IModularFeatures::Get();
				const FName FeatureName = UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName();
				for (UE::Anim::DataModel::IAnimationDataModels* Feature : SuspendedFeatures)
				{
					Features.RegisterModularFeature(FeatureName, Feature);
				}
			}
		};
		const FScopedLegacyAnimDataModel ScopedLegacyModel;

		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(InSkeleton);
		Sequence->bEnableRootMotion = true;

		const FFrameRate FrameRate(InFps, 1);
		const int32 NumFrames = FMath::Max(1, FMath::CeilToInt(InDurationSeconds * InFps));
		const FName RootBoneName = InSkeleton->GetReferenceSkeleton().GetBoneName(0);
		const FTransform RootRefTransform = InSkeleton->GetReferenceSkeleton().GetRefBonePose()[0];

		TArray<FVector3f> PosKeys;
		TArray<FQuat4f> RotKeys;
		TArray<FVector3f> ScaleKeys;
		PosKeys.Reserve(NumFrames + 1);
		RotKeys.Reserve(NumFrames + 1);
		ScaleKeys.Reserve(NumFrames + 1);
		for (int32 Key = 0; Key <= NumFrames; ++Key)
		{
			const float KeyTime = static_cast<float>(Key) / static_cast<float>(InFps);
			PosKeys.Add(FVector3f(RootRefTransform.GetTranslation() + InRootVelocity * KeyTime));
			RotKeys.Add(FQuat4f(RootRefTransform.GetRotation()));
			ScaleKeys.Add(FVector3f(RootRefTransform.GetScale3D()));
		}

		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFNotifyPipelineTest", "InitRootMotionSequence", "InitRootMotionSequence"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FrameRate, false);
		Controller.SetNumberOfFrames(NumFrames, false);
		Controller.AddBoneCurve(RootBoneName, false);
		Controller.SetBoneTrackKeys(RootBoneName, PosKeys, RotKeys, ScaleKeys, false);
		// Imports mark the model populated before closing the bracket - without it the authored track never reaches the samplers.
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);

		// Samplers read the compressed side, which is still the empty initialize-time state here - compress the authored track synchronously.
		Sequence->CacheDerivedDataForCurrentPlatform();
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	// Adds a UUAFAnimNotify placement at InTime. IAnimationDataController doesn't expose notify-track
	// manipulation, so we mutate the sequence's Notifies + AnimNotifyTracks arrays directly.
	static void AddUAFNotifyToSequence(UAnimSequence* InSequence, UUAFAnimNotify* InNotify, float InTime)
	{
		FAnimNotifyEvent NotifyEvent;
		NotifyEvent.NotifyName = TEXT("TestUAFNotify");
		NotifyEvent.Notify = InNotify;
		NotifyEvent.SetTime(InTime);
		NotifyEvent.TrackIndex = 0;
		const int32 NotifyIndex = InSequence->Notifies.Add(NotifyEvent);

		if (InSequence->AnimNotifyTracks.Num() == 0)
		{
			FAnimNotifyTrack Track;
			Track.TrackName = TEXT("UAFNotifyTrack");
			Track.TrackColor = FLinearColor::White;
			InSequence->AnimNotifyTracks.Add(MoveTemp(Track));
		}
		InSequence->AnimNotifyTracks[0].Notifies.Add(&InSequence->Notifies[NotifyIndex]);
	}

	// Handler is EditDefaultsOnly (per notify CLASS), which is where the dispatcher resolves it. Set it on
	// the instance (so the entry is collected) and on the notify class CDO (so the dispatch finds it).
	static void SetNotifyHandler(UUAFAnimNotify* InNotify, UUAFNotifyHandler* InHandler)
	{
		InNotify->Handler = InHandler;
		GetMutableDefault<UUAFAnimNotify>(InNotify->GetClass())->Handler = InHandler;
	}
	static void SetNotifyHandler(UUAFAnimNotifyState* InNotify, UUAFNotifyHandler* InHandler)
	{
		InNotify->Handler = InHandler;
		GetMutableDefault<UUAFAnimNotifyState>(InNotify->GetClass())->Handler = InHandler;
	}

	// Adds a UUAFAnimNotifyState placement spanning [InStart, InStart+InDuration]. The per-track instance
	// is stored on FAnimNotifyEvent::NotifyStateClass (an Instanced field despite the name).
	static void AddUAFNotifyStateToSequence(UAnimSequence* InSequence, UUAFAnimNotifyState* InNotifyState, float InStart, float InDuration)
	{
		FAnimNotifyEvent NotifyEvent;
		NotifyEvent.NotifyName = TEXT("TestUAFNotifyState");
		NotifyEvent.NotifyStateClass = InNotifyState;
		NotifyEvent.SetTime(InStart);
		NotifyEvent.SetDuration(InDuration);
		NotifyEvent.TrackIndex = 0;
		const int32 NotifyIndex = InSequence->Notifies.Add(NotifyEvent);

		if (InSequence->AnimNotifyTracks.Num() == 0)
		{
			FAnimNotifyTrack Track;
			Track.TrackName = TEXT("UAFNotifyTrack");
			Track.TrackColor = FLinearColor::White;
			InSequence->AnimNotifyTracks.Add(MoveTemp(Track));
		}
		InSequence->AnimNotifyTracks[0].Notifies.Add(&InSequence->Notifies[NotifyIndex]);

		// What the editor does when a state is placed: a spawn state with no tag flags the sequence as needing an implicit site.
		UE::UAF::Notify::UpdateNotifyAssetInfo(*InSequence);
	}

	// Locates the FRigUnit_HandleNotifyTick event node inside the given graph.
	static URigVMUnitNode* FindHandleNotifyTickEventNode(URigVMGraph* InGraph)
	{
		if (InGraph == nullptr)
		{
			return nullptr;
		}
		for (URigVMNode* Node : InGraph->GetNodes())
		{
			if (URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node))
			{
				if (UnitNode->GetScriptStruct() == FRigUnit_HandleNotifyTick::StaticStruct())
				{
					return UnitNode;
				}
			}
		}
		return nullptr;
	}

	// Adds an FRigVMDispatch_GetObjectProperty node reading InPropertyName (on InNotifyClass) into a value
	// of type InValueCPPType. Caller wires Object input + Value output.
	static URigVMNode* AddGetObjectPropertyDispatch(
		URigVMController* InController,
		UClass* InNotifyClass,
		FName InPropertyName,
		const FString& InValueCPPType,
		FVector2D InPosition)
	{
		FProperty* Property = InNotifyClass->FindPropertyByName(InPropertyName);
		if (Property == nullptr)
		{
			return nullptr;
		}
		URigVMNode* GetterNode = InController->AddTemplateNode(
			FRigVMDispatch_GetObjectProperty().GetTemplateNotation(),
			InPosition, FString(), /*bSetupUndoRedo=*/ false);
		if (GetterNode == nullptr)
		{
			return nullptr;
		}

		FAnimNextFieldPath FieldPath;
		FieldPath.FieldPath = Property;
		FString FieldPathDefault;
		FAnimNextFieldPath::StaticStruct()->ExportText(FieldPathDefault, &FieldPath, nullptr, nullptr, PPF_None, nullptr);

		URigVMPin* PropertyPin = GetterNode->FindPin(FRigVMDispatch_GetObjectProperty::PropertyName.ToString());
		if (PropertyPin == nullptr || !InController->SetPinDefaultValue(PropertyPin, FieldPathDefault, true, /*bSetupUndoRedo=*/ false, /*bMergeUndoAction=*/ false))
		{
			return nullptr;
		}

		URigVMPin* ValuePin = GetterNode->FindPin(FRigVMDispatch_GetObjectProperty::ValueName.ToString());
		if (ValuePin == nullptr || !ValuePin->IsWildCard())
		{
			return nullptr;
		}
		const TRigVMTypeIndex ValueTypeIndex = FRigVMRegistry::Get().GetTypeIndex(*InValueCPPType, nullptr);
		if (ValueTypeIndex == INDEX_NONE || !InController->ResolveWildCardPin(ValuePin->GetPinPath(), ValueTypeIndex, /*bSetupUndoRedo=*/ false))
		{
			return nullptr;
		}

		return GetterNode;
	}

	// Finds the first event RigUnit node of the given struct type inside the graph.
	static URigVMUnitNode* FindEventNodeByStruct(URigVMGraph* InGraph, UScriptStruct* InStruct)
	{
		if (InGraph == nullptr)
		{
			return nullptr;
		}
		for (URigVMNode* Node : InGraph->GetNodes())
		{
			if (URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node))
			{
				if (UnitNode->GetScriptStruct() == InStruct)
				{
					return UnitNode;
				}
			}
		}
		return nullptr;
	}

	// Builds the exported FUAFAnimNodeDescEx text for a Blend-By-Bool node: FalseNode plays InFalseSeq,
	// TrueNode plays InTrueSeq (both ForceLoop), transition duration InTransitionDuration, BoolValue bound
	// to InBoolVar on InBoolSV. The binding is REQUIRED — without it BlendByBool collapses to a static child
	// and never builds the live transition node these tests rely on for per-source weight + IsBlendingOut.
	static FString MakeBlendByBoolAnimNodeDescText(
		UAnimSequence* InFalseSeq, UAnimSequence* InTrueSeq, float InTransitionDuration,
		FName InBoolVar, const UObject* InBoolSV)
	{
		using namespace UE::UAF;

		auto MakePlayer = [](UAnimSequence* InSeq) -> FUAFAnimNodeDescEx
		{
			TInstancedStruct<FUAFAnimNodeDesc> Base;
			Base.InitializeAs<FUAFSequencePlayerNodeDesc>();
			FUAFSequencePlayerNodeDesc& D = Base.GetMutable<FUAFSequencePlayerNodeDesc>();
			D.Sequence = InSeq;
			D.LoopMode = EAnimAssetLoopMode::ForceLoop;
			FUAFAnimNodeDescEx Ex;
			Ex.SetBase(Base);
			return Ex;
		};

		TInstancedStruct<FUAFAnimNodeDesc> BlendBase;
		BlendBase.InitializeAs<FUAFBlendByBoolNodeDesc>();
		FUAFBlendByBoolNodeDesc& BBD = BlendBase.GetMutable<FUAFBlendByBoolNodeDesc>();
		BBD.FalseNode = MakePlayer(InFalseSeq);
		BBD.TrueNode  = MakePlayer(InTrueSeq);
		BBD.Transition.InitializeAs<FUAFSimpleTransitionDesc>();
		BBD.Transition.GetMutable<FUAFSimpleTransitionDesc>().Duration = InTransitionDuration;

		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(InBoolVar, InBoolSV);
		BBD.BoolValue.SetBinding(Binding);

		FUAFAnimNodeDescEx AnimNodeDescEx;
		AnimNodeDescEx.SetBase(BlendBase);

		FString DefaultValue;
		FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);
		return DefaultValue;
	}

	// Places a UUAFNotifyPipelineParamTestNotifyState span on InSequence with the given Handler + per-instance
	// TestFlag, spanning [InStart, InStart+InDuration].
	static UUAFNotifyPipelineParamTestNotifyState* PlaceParamStateNotify(
		UAnimSequence* InSequence, UUAFNotifyHandler* InHandler, bool InTestFlag, float InStart, float InDuration)
	{
		UUAFNotifyPipelineParamTestNotifyState* StateNotify = NewObject<UUAFNotifyPipelineParamTestNotifyState>(InSequence);
		SetNotifyHandler(StateNotify, InHandler);
		StateNotify->TestFlag = InTestFlag;
		AddUAFNotifyStateToSequence(InSequence, StateNotify, InStart, InDuration);
		return StateNotify;
	}

	// Wires a handler's HandleNotifyTick to read NotifyInstance->TestFlag off the per-fire state instance
	// and write it into SV bool InObservedVar. Recompiles. Returns false on any wiring failure.
	static bool WireStateTickTestFlagToObservedBool(UUAFNotifyHandler* InHandler, UClass* InStateClass, FName InObservedVar)
	{
		UAnimNextEventGraphEntry* EG = FindEventGraphEntry(InHandler);
		URigVMGraph* Graph = GetGraphFromEntry(EG);
		if (Graph == nullptr)
		{
			return false;
		}
		URigVMUnitNode* TickNode = FindHandleNotifyTickEventNode(Graph);
		if (TickNode == nullptr)
		{
			return false;
		}
		UUAFRigVMAssetEditorData* ED = UE::UAF::UncookedOnly::FUtils::GetEditorData(InHandler);
		URigVMController* Ctrl = CastChecked<IRigVMClientHost>(ED)->GetController(Graph);
		URigVMNode* Getter = AddGetObjectPropertyDispatch(Ctrl, InStateClass, TEXT("TestFlag"), TEXT("bool"), FVector2D(400.0f, 0.0f));
		URigVMVariableNode* SetNode = AddVariableSetterNode(InHandler, Graph, InObservedVar, TEXT("bool"));
		if (Getter == nullptr || SetNode == nullptr)
		{
			return false;
		}
		bool bOk = true;
		bOk &= UAFTestsUtilities::LinkPinsInGraph(InHandler, Graph,
			TickNode->GetName() + TEXT(".ExecuteContext"), SetNode->GetName() + TEXT(".ExecuteContext"));
		bOk &= UAFTestsUtilities::LinkPinsInGraph(InHandler, Graph,
			TickNode->GetName() + TEXT(".Payload.NotifyInstance"),
			Getter->GetName() + TEXT(".") + FRigVMDispatch_GetObjectProperty::ObjectName.ToString());
		bOk &= UAFTestsUtilities::LinkPinsInGraph(InHandler, Graph,
			Getter->GetName() + TEXT(".") + FRigVMDispatch_GetObjectProperty::ValueName.ToString(),
			SetNode->GetName() + TEXT(".Value"));
		UUAFRigVMAssetLibrary::RecompileVM(InHandler);
		return bOk;
	}

	// Wires the event node so InCounterVar += 1.0 (float SV accumulator). Does NOT recompile.
	// Returns false on any wiring failure.
	static bool WireEventNodeIncrementsCounter(UUAFNotifyHandler* InHandler, URigVMGraph* InGraph, URigVMUnitNode* InEventNode, FName InCounterVar)
	{
		if (InEventNode == nullptr)
		{
			return false;
		}
		URigVMVariableNode* GetNode = UAFTestsUtilities::AddVariableGetterNode(InHandler, InGraph, InCounterVar, TEXT("float"));
		URigVMVariableNode* SetNode = AddVariableSetterNode(InHandler, InGraph, InCounterVar, TEXT("float"));
		if (GetNode == nullptr || SetNode == nullptr)
		{
			return false;
		}
		UUAFRigVMAssetEditorData* ED = UE::UAF::UncookedOnly::FUtils::GetEditorData(InHandler);
		URigVMController* Ctrl = CastChecked<IRigVMClientHost>(ED)->GetController(InGraph);
		URigVMUnitNode* AddNode = Ctrl->AddUnitNode(FRigVMFunction_MathFloatAdd::StaticStruct(), TEXT("Execute"), FVector2D(200.0, 0.0), FString(), /*bSetupUndoRedo=*/ true);
		if (AddNode == nullptr)
		{
			return false;
		}
		if (!Ctrl->SetPinDefaultValue(AddNode->GetName() + TEXT(".B"), TEXT("1.0"), false, true, false, false))
		{
			return false;
		}
		bool bOk = true;
		bOk &= UAFTestsUtilities::LinkPinsInGraph(InHandler, InGraph, InEventNode->GetName() + TEXT(".ExecuteContext"), SetNode->GetName() + TEXT(".ExecuteContext"));
		bOk &= UAFTestsUtilities::LinkPinsInGraph(InHandler, InGraph, GetNode->GetName() + TEXT(".Value"), AddNode->GetName() + TEXT(".A"));
		bOk &= UAFTestsUtilities::LinkPinsInGraph(InHandler, InGraph, AddNode->GetName() + TEXT(".Result"), SetNode->GetName() + TEXT(".Value"));
		return bOk;
	}

	// Builds a UUAFSystem referencing InSV that runs a Blend-By-Bool node wired to PrePhysics, then
	// recompiles. Returns the system (or nullptr on any failure).
	static UUAFSystem* BuildBlendByBoolSystem(UUAFSharedVariables* InSV, UAnimSequence* InFalseSeq, UAnimSequence* InTrueSeq, float InTransitionDuration, FName InBoolVar)
	{
		UUAFSystem* System = Cast<UUAFSystem>(
			UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
		if (System == nullptr || UAFTestsUtilities::AddSharedVariables(System, InSV) == nullptr)
		{
			return nullptr;
		}

		UUAFSystem_EditorData* SystemED = Cast<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		IRigVMClientHost* Host = Cast<IRigVMClientHost>(SystemED);
		if (Host == nullptr)
		{
			return nullptr;
		}
		URigVMGraph* RigGraph = Host->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
		UEdGraph* ParentGraph = Cast<UEdGraph>(Host->GetEditorObjectForRigVMGraph(RigGraph));

		TArray<UEdGraphPin*> FromPins;
		UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(ParentGraph,
			FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
		if (RunAnimNode == nullptr)
		{
			return nullptr;
		}

		const FString DescText = MakeBlendByBoolAnimNodeDescText(InFalseSeq, InTrueSeq, InTransitionDuration, InBoolVar, InSV);
		URigVMController* Ctrl = Host->GetController(RigGraph);
		if (Ctrl == nullptr
			|| !Ctrl->SetPinDefaultValue(RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DescText, true, true, false, false))
		{
			return nullptr;
		}
		if (!UAFTestsUtilities::AddLink(System,
			TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
			RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext")))
		{
			return nullptr;
		}
		UUAFRigVMAssetLibrary::RecompileVM(System);
		return System;
	}
}

TEST_CLASS(FUAFNotifyHandlerPipelineTests, "Animation.UAF.NotifyHandler.Pipeline")
{
	// Result of one RunStateDiscriminator pass. bBuilt is false if any setup step failed, so a silent
	// build failure can't masquerade as a wrong-winner result.
	struct FStateDiscriminatorResult
	{
		bool bBuilt = false;
		bool ObservedFlag = false;
	};

	// Drives the MostRecentlyActive-vs-HighestWeight state-notify discriminator for one filter mode and
	// returns the observed winner flag. Two looping sequences each carry a same-class span (FalseSeq's
	// TestFlag=false, TrueSeq's true); a bound Blend-By-Bool (0.8s transition) settles on FalseSeq, then
	// toggles. Read on the SECOND post-toggle tick, where the weight differential is unambiguous: the
	// source (FalseSeq) blends OUT at the HIGHER weight (~0.75) and the target (TrueSeq) IN at ~0.25, so
	// HighestWeight must pick the source (false) and MostRecentlyActive the blending-in target (true).
	// ObservedFlag is seeded opposite the expected winner so the assertion can't pass vacuously.
	static FStateDiscriminatorResult RunStateDiscriminator(EUAFNotifyFilterMode InMode, bool InSeedObserved)
	{
		using namespace UE::UAF::Tests;
		using namespace UE::UAF::Tests::NotifyHandler;
		using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

		FStateDiscriminatorResult Result;

		USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
		if (SkeletalMesh == nullptr)
		{
			return Result;
		}
		USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
		UAnimSequence* FalseSeq = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
		UAnimSequence* TrueSeq  = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
		if (FalseSeq == nullptr || TrueSeq == nullptr)
		{
			return Result;
		}

		UUAFSharedVariables* SV = Cast<UUAFSharedVariables>(
			UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
				UUAFSharedVariables::StaticClass(), TEXT("SV_StateDiscriminator")));
		if (SV == nullptr)
		{
			return Result;
		}
		UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(), TEXT("Pick"),         TEXT("False"));
		UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(), TEXT("ObservedFlag"), TEXT("False"));
		UUAFRigVMAssetLibrary::RecompileVM(SV);

		UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
		if (Handler == nullptr || UAFTestsUtilities::AddSharedVariables(Handler, SV) == nullptr)
		{
			return Result;
		}
		Handler->SetNotifyClass(UUAFNotifyPipelineParamTestNotifyState::StaticClass());
		Handler->SetFilterMode(InMode);
		if (!WireStateTickTestFlagToObservedBool(Handler, UUAFNotifyPipelineParamTestNotifyState::StaticClass(), TEXT("ObservedFlag")))
		{
			return Result;
		}

		// Same-class span on BOTH sequences, distinguished only by per-instance TestFlag; spans cover the
		// whole sub-1s window so both stay active across the transition.
		PlaceParamStateNotify(FalseSeq, Handler, /*TestFlag=*/ false, /*Start=*/ 0.0f, /*Duration=*/ 0.95f);
		PlaceParamStateNotify(TrueSeq,  Handler, /*TestFlag=*/ true,  /*Start=*/ 0.0f, /*Duration=*/ 0.95f);

		UUAFSystem* System = BuildBlendByBoolSystem(SV, FalseSeq, TrueSeq, /*TransitionDuration=*/ 0.8f, TEXT("Pick"));
		if (System == nullptr)
		{
			return Result;
		}

		UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
		if (World == nullptr)
		{
			return Result;
		}
		UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
		if (!SystemRef.IsValid())
		{
			return Result;
		}

		FStubOutputAdapter Adapter;
		Adapter.SkeletalMesh = SkeletalMesh;
		SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
		{
			InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
			{
				InOutputComp.BindSystemOutputAdapter(Adapter);
			});
		});

		const FAnimNextVariableReference PickRef     = FAnimNextVariableReference::FromName(TEXT("Pick"), SV);
		const FAnimNextVariableReference ObservedRef = FAnimNextVariableReference::FromName(TEXT("ObservedFlag"), SV);
		auto SetBoolVia = [&](const FAnimNextVariableReference& InRef, bool InValue)
		{
			uint8 Buf = InValue ? 1 : 0;
			return SystemRef.DebugWriteInternalVariable(InRef, FAnimNextParamType::GetType<bool>(), [&Buf](TArrayView<uint8> InData) { InData[0] = Buf; }) == EPropertyBagResult::Success;
		};
		auto GetBoolVia = [&](const FAnimNextVariableReference& InRef)
		{
			uint8 Buf = 0;
			SystemRef.DebugReadInternalVariable(InRef, FAnimNextParamType::GetType<bool>(),
				[&Buf](TConstArrayView<uint8> InData) { if (InData.Num() > 0) Buf = InData[0]; });
			return Buf != 0; //-V547
		};

		const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

		// Settle: Pick=false, two ticks → FalseSeq is the sole active instance (its Tick writes false).
		SetBoolVia(PickRef, false);
		SystemRef.RunEvent(PrePhysics, 0.1f);
		SystemRef.RunEvent(PrePhysics, 0.1f);

		SetBoolVia(ObservedRef, InSeedObserved);

		// Toggle → transition starts; advance two ticks and read on the second (see header comment).
		SetBoolVia(PickRef, true);
		SystemRef.RunEvent(PrePhysics, 0.1f);
		SystemRef.RunEvent(PrePhysics, 0.1f);

		Result.ObservedFlag = GetBoolVia(ObservedRef);
		Result.bBuilt = true;

		SystemRef.Reset();
		return Result;
	}

	struct FCrossSeqDebounceResult
	{
		bool bBuilt = false;
		float CountAfterFirst = -1.0f;
		float CountAfterCross = -1.0f;
	};

	// Drives the cross-sequence debounce scenario for one debounce filter mode. FalseSeq's notify fires
	// first (Count→1); after advancing past it we toggle to TrueSeq whose notify crosses inside the window
	// but on a DIFFERENT SourceAnim and must be suppressed (Count stays 1). Singleton groups here, so the
	// in-group selector is a no-op and the test isolates the debounce window + same-anim-vs-different rule.
	static FCrossSeqDebounceResult RunCrossSequenceDebounce(EUAFNotifyFilterMode InMode)
	{
		using namespace UE::UAF::Tests;
		using namespace UE::UAF::Tests::NotifyHandler;
		using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

		FCrossSeqDebounceResult Result;

		USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
		if (SkeletalMesh == nullptr)
		{
			return Result;
		}
		USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
		UAnimSequence* FalseSeq = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
		UAnimSequence* TrueSeq  = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
		if (FalseSeq == nullptr || TrueSeq == nullptr)
		{
			return Result;
		}

		UUAFSharedVariables* SV = Cast<UUAFSharedVariables>(
			UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
				UUAFSharedVariables::StaticClass(), TEXT("SV_CrossSeqDebounce")));
		if (SV == nullptr)
		{
			return Result;
		}
		UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(),  TEXT("Pick"),  TEXT("False"));
		UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<float>(), TEXT("Count"), TEXT("0.0"));
		UUAFRigVMAssetLibrary::RecompileVM(SV);

		UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
		if (Handler == nullptr || UAFTestsUtilities::AddSharedVariables(Handler, SV) == nullptr)
		{
			return Result;
		}
		Handler->SetFilterMode(InMode);
		Handler->SetDebounceTime(100.0f);   // window covers the whole test; only the same-anim rule lets a fire through.
		{
			UAnimNextEventGraphEntry* EG = FindEventGraphEntry(Handler);
			URigVMGraph* Graph = GetGraphFromEntry(EG);
			URigVMUnitNode* EventNode = Graph ? FindHandleNotifyEventNode(Graph) : nullptr;
			if (EventNode == nullptr || !WireEventNodeIncrementsCounter(Handler, Graph, EventNode, TEXT("Count")))
			{
				return Result;
			}
			UUAFRigVMAssetLibrary::RecompileVM(Handler);
		}

		// One same-class notify near the start of EACH sequence.
		{
			UUAFAnimNotify* N1 = NewObject<UUAFAnimNotify>(FalseSeq);
			SetNotifyHandler(N1, Handler);
			AddUAFNotifyToSequence(FalseSeq, N1, /*Time=*/ 0.05f);
			UUAFAnimNotify* N2 = NewObject<UUAFAnimNotify>(TrueSeq);
			SetNotifyHandler(N2, Handler);
			AddUAFNotifyToSequence(TrueSeq, N2, /*Time=*/ 0.05f);
		}

		// Short transition (0.1s) so the two notifies land in separate drains (no grouping), isolating the debounce.
		UUAFSystem* System = BuildBlendByBoolSystem(SV, FalseSeq, TrueSeq, /*TransitionDuration=*/ 0.1f, TEXT("Pick"));
		if (System == nullptr)
		{
			return Result;
		}

		UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
		if (World == nullptr)
		{
			return Result;
		}
		UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
		if (!SystemRef.IsValid())
		{
			return Result;
		}
		FStubOutputAdapter Adapter;
		Adapter.SkeletalMesh = SkeletalMesh;
		SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
		{
			InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
			{
				InOutputComp.BindSystemOutputAdapter(Adapter);
			});
		});

		const FAnimNextVariableReference PickRef  = FAnimNextVariableReference::FromName(TEXT("Pick"),  SV);
		const FAnimNextVariableReference CountRef = FAnimNextVariableReference::FromName(TEXT("Count"), SV);
		auto SetPick = [&](bool InValue)
		{
			uint8 Buf = InValue ? 1 : 0;
			return SystemRef.DebugWriteInternalVariable(PickRef, FAnimNextParamType::GetType<bool>(), [&Buf](TArrayView<uint8> InData) { InData[0] = Buf; }) == EPropertyBagResult::Success;
		};
		auto GetCount = [&]()
		{
			float Out = -1.0f;
			SystemRef.DebugReadInternalVariable(CountRef, FAnimNextParamType::GetType<float>(),
				[&Out](TConstArrayView<uint8> InData) { if (InData.Num() >= sizeof(float)) { FMemory::Memcpy(&Out, InData.GetData(), sizeof(float)); } });
			return Out;
		};
		const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

		// Cross FalseSeq's notify@0.05 → fires (SourceAnim=FalseSeq), Count→1.
		SetPick(false);
		SystemRef.RunEvent(PrePhysics, 0.1f);
		Result.CountAfterFirst = GetCount();

		// Advance FalseSeq past its notify (no re-cross) so it won't fire again this window.
		SystemRef.RunEvent(PrePhysics, 0.1f);
		SystemRef.RunEvent(PrePhysics, 0.1f);

		// Toggle → TrueSeq's notify@0.05 crosses within the window but on a DIFFERENT SourceAnim → blocked.
		SetPick(true);
		SystemRef.RunEvent(PrePhysics, 0.1f);
		SystemRef.RunEvent(PrePhysics, 0.1f);
		Result.CountAfterCross = GetCount();
		Result.bBuilt = true;

		SystemRef.Reset();
		return Result;
	}

	// A transition target's first-window point notify IS produced once the transition starts, and at a
	// meaningful (non-zero) blend weight. Long 0.8s transition; only the TARGET carries a notify, fired
	// with FireAll + TriggerWeightThreshold < 0 so the recording handler sees the raw production + weight.
	TEST_METHOD(Validate_TransitionTarget_FirstWindowNotify_ProducedWithWeight)
	{
		TestCommandBuilder
			.Do(TEXT("Measure transition-target first-window notify production + weight"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				UUAFRecordingPointTestHandler::FireCount = 0;
				UUAFRecordingPointTestHandler::LastWeight = -1.0f;
				UUAFRecordingPointTestHandler::Weights.Reset();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				ASSERT_THAT(IsNotNull(Skeleton));

				UAnimSequence* FalseSeq = CreateTransientAnimSequence(Skeleton, 1.0f, 30);
				UAnimSequence* TrueSeq  = CreateTransientAnimSequence(Skeleton, 1.0f, 30);
				ASSERT_THAT(IsNotNull(FalseSeq));
				ASSERT_THAT(IsNotNull(TrueSeq));

				UUAFSharedVariables* SV = Cast<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_Issue2Validate")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(), TEXT("Pick"), TEXT("False"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UUAFRecordingPointTestHandler* HandlerCDO = GetMutableDefault<UUAFRecordingPointTestHandler>();
				HandlerCDO->SetFilterMode(EUAFNotifyFilterMode::FireAll);

				// Notify near the TARGET's start; threshold < 0 so nothing is weight-filtered.
				UUAFAnimNotify* N = NewObject<UUAFAnimNotify>(TrueSeq);
				SetNotifyHandler(N, HandlerCDO);
				AddUAFNotifyToSequence(TrueSeq, N, /*Time=*/ 0.05f);
				TrueSeq->Notifies.Last().TriggerWeightThreshold = -1.0f;

				UUAFSystem* System = BuildBlendByBoolSystem(SV, FalseSeq, TrueSeq, /*TransitionDuration=*/ 0.8f, TEXT("Pick"));
				ASSERT_THAT(IsNotNull(System));

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference PickRef = FAnimNextVariableReference::FromName(TEXT("Pick"), SV);
				auto SetPick = [&](bool InValue)
				{
					uint8 Buf = InValue ? 1 : 0;
					return SystemRef.DebugWriteInternalVariable(PickRef, FAnimNextParamType::GetType<bool>(), [&Buf](TArrayView<uint8> InData) { InData[0] = Buf; }) == EPropertyBagResult::Success;
				};
				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				// Settle on FalseSeq (no notify), two ticks.
				SetPick(false);
				SystemRef.RunEvent(PrePhysics, 0.1f);
				SystemRef.RunEvent(PrePhysics, 0.1f);
				const int32 FireCountBeforeToggle = UUAFRecordingPointTestHandler::FireCount;

				// Toggle → transition to TrueSeq starts. Capture FireCount per tick across the activation.
				SetPick(true);
				TArray<int32> FireCountPerTick;
				for (int32 i = 0; i < 6; ++i)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
					FireCountPerTick.Add(UUAFRecordingPointTestHandler::FireCount);
				}

				const FString PerTickStr = FString::JoinBy(FireCountPerTick, TEXT(","), [](int32 V){ return FString::FromInt(V); });
				const FString WeightsStr = FString::JoinBy(UUAFRecordingPointTestHandler::Weights, TEXT(","), [](float V){ return FString::SanitizeFloat(V); });
				UE_LOGF(LogTemp, Display, "[Issue2] FireCountBeforeToggle=%d  FireCountPerTick=[%ls]  Weights=[%ls]",
					FireCountBeforeToggle, *PerTickStr, *WeightsStr);

				// Every recorded fire is the target's (FalseSeq carries no notify), so a fire proves the
				// target's first-window notify was produced once the transition started.
				ASSERT_THAT(IsTrue(UUAFRecordingPointTestHandler::FireCount > FireCountBeforeToggle));
				ASSERT_THAT(IsTrue(UUAFRecordingPointTestHandler::Weights.Num() > 0));
				// ...at a clearly non-zero blend weight (recorded raw, threshold < 0).
				ASSERT_THAT(IsTrue(UUAFRecordingPointTestHandler::LastWeight > 0.01f));

				SystemRef.Reset();
			});
	}

	// A transition target's span-notify Begin fires on the FIRST post-toggle (activation) tick — no
	// first-eval gap. Long 0.8s transition; only the TARGET carries the span.
	TEST_METHOD(Validate_TransitionTarget_FirstWindowStateNotify_BeginsOnActivationTick)
	{
		TestCommandBuilder
			.Do(TEXT("Measure transition-target span-notify Begin on the activation tick"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				UUAFRecordingStateTestHandler::BeginCount = 0;
				UUAFRecordingStateTestHandler::TickCount = 0;
				UUAFRecordingStateTestHandler::EndCount = 0;
				UUAFRecordingStateTestHandler::BeginWeights.Reset();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				ASSERT_THAT(IsNotNull(Skeleton));

				UAnimSequence* FalseSeq = CreateTransientAnimSequence(Skeleton, 1.0f, 30);
				UAnimSequence* TrueSeq  = CreateTransientAnimSequence(Skeleton, 1.0f, 30);
				ASSERT_THAT(IsNotNull(FalseSeq));
				ASSERT_THAT(IsNotNull(TrueSeq));

				UUAFSharedVariables* SV = Cast<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_Issue2StateValidate")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(), TEXT("Pick"), TEXT("False"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UUAFRecordingStateTestHandler* HandlerCDO = GetMutableDefault<UUAFRecordingStateTestHandler>();
				HandlerCDO->SetFilterMode(EUAFNotifyFilterMode::FireAll);

				// A span on the TARGET covering the window; the only state notify in the system.
				UUAFAnimNotifyState* StateNotify = NewObject<UUAFAnimNotifyState>(TrueSeq);
				SetNotifyHandler(StateNotify, HandlerCDO);
				AddUAFNotifyStateToSequence(TrueSeq, StateNotify, /*Start=*/ 0.0f, /*Duration=*/ 0.95f);

				UUAFSystem* System = BuildBlendByBoolSystem(SV, FalseSeq, TrueSeq, /*TransitionDuration=*/ 0.8f, TEXT("Pick"));
				ASSERT_THAT(IsNotNull(System));

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference PickRef = FAnimNextVariableReference::FromName(TEXT("Pick"), SV);
				auto SetPick = [&](bool InValue)
				{
					uint8 Buf = InValue ? 1 : 0;
					return SystemRef.DebugWriteInternalVariable(PickRef, FAnimNextParamType::GetType<bool>(), [&Buf](TArrayView<uint8> InData) { InData[0] = Buf; }) == EPropertyBagResult::Success;
				};
				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				// Settle on FalseSeq (no notify), two ticks.
				SetPick(false);
				SystemRef.RunEvent(PrePhysics, 0.1f);
				SystemRef.RunEvent(PrePhysics, 0.1f);
				const int32 BeginBeforeToggle = UUAFRecordingStateTestHandler::BeginCount;

				// Toggle → transition starts. Record Begin count per tick across the activation.
				SetPick(true);
				TArray<int32> BeginPerTick;
				TArray<int32> TickPerTick;
				for (int32 i = 0; i < 4; ++i)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
					BeginPerTick.Add(UUAFRecordingStateTestHandler::BeginCount);
					TickPerTick.Add(UUAFRecordingStateTestHandler::TickCount);
				}

				const FString BeginStr = FString::JoinBy(BeginPerTick, TEXT(","), [](int32 V){ return FString::FromInt(V); });
				const FString TickStr  = FString::JoinBy(TickPerTick,  TEXT(","), [](int32 V){ return FString::FromInt(V); });
				UE_LOGF(LogTemp, Display, "[Issue2-State] BeginBeforeToggle=%d  BeginPerTick=[%ls]  TickPerTick=[%ls]",
					BeginBeforeToggle, *BeginStr, *TickStr);

				ASSERT_THAT(IsTrue(BeginPerTick.Num() > 0));
				ASSERT_THAT(IsTrue(BeginPerTick[0] > BeginBeforeToggle));
				ASSERT_THAT(IsTrue(TickPerTick[0] > 0));

				SystemRef.Reset();
			});
	}

	// A state span whose source weight is below its TriggerWeightThreshold dispatches nothing. The
	// threshold is raised above any achievable weight (max 1.0), so Begin/Tick/End all stay 0.
	TEST_METHOD(Filter_StateNotify_BelowTriggerWeightThreshold_Suppressed)
	{
		TestCommandBuilder
			.Do(TEXT("State notify below TriggerWeightThreshold dispatches nothing (Begin==Tick==End==0)"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				UUAFRecordingStateTestHandler::BeginCount = 0;
				UUAFRecordingStateTestHandler::TickCount = 0;
				UUAFRecordingStateTestHandler::EndCount = 0;
				UUAFRecordingStateTestHandler::BeginWeights.Reset();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				ASSERT_THAT(IsNotNull(Skeleton));

				UAnimSequence* FalseSeq = CreateTransientAnimSequence(Skeleton, 1.0f, 30);
				UAnimSequence* TrueSeq  = CreateTransientAnimSequence(Skeleton, 1.0f, 30);
				ASSERT_THAT(IsNotNull(FalseSeq));
				ASSERT_THAT(IsNotNull(TrueSeq));

				UUAFSharedVariables* SV = Cast<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_StateWeightGate")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(), TEXT("Pick"), TEXT("False"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UUAFRecordingStateTestHandler* HandlerCDO = GetMutableDefault<UUAFRecordingStateTestHandler>();
				HandlerCDO->SetFilterMode(EUAFNotifyFilterMode::FireAll);

				UUAFAnimNotifyState* StateNotify = NewObject<UUAFAnimNotifyState>(TrueSeq);
				SetNotifyHandler(StateNotify, HandlerCDO);
				AddUAFNotifyStateToSequence(TrueSeq, StateNotify, /*Start=*/ 0.0f, /*Duration=*/ 0.95f);
				// Threshold above any achievable blend weight (<= 1.0) so the span is always gated.
				TrueSeq->Notifies.Last().TriggerWeightThreshold = 2.0f;

				UUAFSystem* System = BuildBlendByBoolSystem(SV, FalseSeq, TrueSeq, /*TransitionDuration=*/ 0.8f, TEXT("Pick"));
				ASSERT_THAT(IsNotNull(System));

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference PickRef = FAnimNextVariableReference::FromName(TEXT("Pick"), SV);
				auto SetPick = [&](bool InValue)
				{
					uint8 Buf = InValue ? 1 : 0;
					return SystemRef.DebugWriteInternalVariable(PickRef, FAnimNextParamType::GetType<bool>(), [&Buf](TArrayView<uint8> InData) { InData[0] = Buf; }) == EPropertyBagResult::Success;
				};
				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				// Drive fully onto TrueSeq (weight reaches 1.0, still below 2.0) and hold across the span.
				SetPick(true);
				for (int32 i = 0; i < 12; ++i) { SystemRef.RunEvent(PrePhysics, 0.1f); }

				ASSERT_THAT(IsTrue(UUAFRecordingStateTestHandler::BeginCount == 0));
				ASSERT_THAT(IsTrue(UUAFRecordingStateTestHandler::TickCount == 0));
				ASSERT_THAT(IsTrue(UUAFRecordingStateTestHandler::EndCount == 0));

				SystemRef.Reset();
			});
	}

	TEST_METHOD(EndToEnd_HandlerCopiesInputToOutput_TwoStates)
	{
		TestCommandBuilder
			.Do(TEXT("Full end-to-end pipeline: UAF System plays anim with UAFNotify; handler copies Input SV → Output SV; verify both states"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				ASSERT_THAT(IsNotNull(Skeleton));
				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SharedVars = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass()));
				ASSERT_THAT(IsNotNull(SharedVars));
				UAFTestsUtilities::AddVariable(SharedVars, FAnimNextParamType::GetType<bool>(), TEXT("Input"),  TEXT("False"));
				UAFTestsUtilities::AddVariable(SharedVars, FAnimNextParamType::GetType<bool>(), TEXT("Output"), TEXT("False"));
				UUAFRigVMAssetLibrary::RecompileVM(SharedVars);

				// Handler copies Input → Output in HandleNotify.
				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SharedVars)));

				UAnimNextEventGraphEntry* HandlerGraphEntry = FindEventGraphEntry(Handler);
				ASSERT_THAT(IsNotNull(HandlerGraphEntry));
				URigVMGraph* HandlerEventGraph = GetGraphFromEntry(HandlerGraphEntry);
				ASSERT_THAT(IsNotNull(HandlerEventGraph));

				URigVMUnitNode* HandleNotifyNode = FindHandleNotifyEventNode(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandleNotifyNode));

				URigVMVariableNode* GetInputNode = UAFTestsUtilities::AddVariableGetterNode(Handler, HandlerEventGraph, TEXT("Input"),  TEXT("bool"));
				ASSERT_THAT(IsNotNull(GetInputNode));
				URigVMVariableNode* SetOutputNode = AddVariableSetterNode(Handler, HandlerEventGraph, TEXT("Output"), TEXT("bool"));
				ASSERT_THAT(IsNotNull(SetOutputNode));

				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".ExecuteContext"),
					SetOutputNode->GetName() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					GetInputNode->GetName() + TEXT(".Value"),
					SetOutputNode->GetName() + TEXT(".Value"))));
				UUAFRigVMAssetLibrary::RecompileVM(Handler);

				UUAFAnimNotify* Notify = NewObject<UUAFAnimNotify>(Sequence);
				ASSERT_THAT(IsNotNull(Notify));
				SetNotifyHandler(Notify, Handler);
				AddUAFNotifyToSequence(Sequence, Notify, /*Time=*/ 0.3f);

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSystemFactory>(GetTransientPackage()),
						UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SharedVars)));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				ASSERT_THAT(IsNotNull(SystemClientHost));
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));

				// Configure the rig unit's AnimNode pin to play our sequence (sequence-player desc).
				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& SeqPlayerDesc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					SeqPlayerDesc.Sequence = Sequence;
					// ForceLoop so the notify at t=0.3s re-fires in every test state (else state 2 never crosses it).
					SeqPlayerDesc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;

					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);

					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);

					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsNotNull(SystemController));

					const FString RunAnimNodeName = RunAnimNode->GetFName().ToString();
					const FString AnimNodePinPath = RunAnimNodeName + TEXT(".AnimNode");
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(AnimNodePinPath, DefaultValue, true, true, false, false)));
				}

				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));

				UUAFRigVMAssetLibrary::RecompileVM(System);

				// FSystemReference directly (no actor/tick plumbing): editor worlds don't auto-tick spawned
				// systems, so we drive RunEvent in-place. Init=None leaves tick functions unregistered.
				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));

				UE::UAF::FSystemReference SystemRef(
					FUAFSystemFactoryAsset_System(System),
					World,
					EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				// Stub adapter so the output component has a SkeletalMesh for its ref pose (else Execute
				// bails before the dispatcher drain).
				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				FAnimNextVariableReference InputRef  = FAnimNextVariableReference::FromName(TEXT("Input"),  SharedVars);
				FAnimNextVariableReference OutputRef = FAnimNextVariableReference::FromName(TEXT("Output"), SharedVars);

				auto SetBoolViaSystemRef = [&](const FAnimNextVariableReference& InRef, bool InValue)
				{
					uint8 Buf = InValue ? 1 : 0;
					const EPropertyBagResult R = SystemRef.DebugWriteInternalVariable(InRef, FAnimNextParamType::GetType<bool>(), [&Buf](TArrayView<uint8> InData) { InData[0] = Buf; });
					return R == EPropertyBagResult::Success;
				};

				auto GetBoolViaSystemRef = [&](const FAnimNextVariableReference& InRef)
				{
					uint8 Buf = 0;
					SystemRef.DebugReadInternalVariable(InRef, FAnimNextParamType::GetType<bool>(),
						[&Buf](TConstArrayView<uint8> InData) { if (InData.Num() > 0) Buf = InData[0]; });
					return Buf != 0; //-V547
				};

				// Each state seeds Output OPPOSITE the expected value, so only a handler that actually wrote
				// can pass (a no-op handler would pass State 2 vacuously since Output defaults to false).
				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				// Input=true → Output=true (seeded false).
				ASSERT_THAT(IsTrue(SetBoolViaSystemRef(OutputRef, false)));
				ASSERT_THAT(IsTrue(SetBoolViaSystemRef(InputRef,  true)));
				// One full loop (1.0s) guarantees at least one crossing of the notify at t=0.3s.
				for (int32 Step = 0; Step < 10; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}
				ASSERT_THAT(IsTrue(GetBoolViaSystemRef(OutputRef)));

				// Input=false → Output=false (seeded true).
				ASSERT_THAT(IsTrue(SetBoolViaSystemRef(OutputRef, true)));
				ASSERT_THAT(IsTrue(SetBoolViaSystemRef(InputRef,  false)));
				for (int32 Step = 0; Step < 10; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}
				ASSERT_THAT(IsFalse(GetBoolViaSystemRef(OutputRef)));

				SystemRef.Reset();
			});
	}

	// A UUAFAnimNotify whose Handler is a native handler CDO fires HandleNotify directly (no RigVM).
	TEST_METHOD(EndToEnd_NativeCppHandler_HandleNotifyInvoked)
	{
		TestCommandBuilder
			.Do(TEXT("Native C++ handler: a UUAFAnimNotify with a native handler CDO fires HandleNotify via the dispatcher (bypassing RigVM)"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				UUAFNativeTestNotifyHandler::FireCount = 0;
				UUAFNativeTestNotifyHandler::bLastNotifyInstanceValid = false;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				ASSERT_THAT(IsNotNull(Skeleton));
				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				// Handler is the NATIVE handler CDO (no asset, no event graph).
				UUAFAnimNotify* Notify = NewObject<UUAFAnimNotify>(Sequence);
				ASSERT_THAT(IsNotNull(Notify));
				SetNotifyHandler(Notify, GetMutableDefault<UUAFNativeTestNotifyHandler>());
				AddUAFNotifyToSequence(Sequence, Notify, /*Time=*/ 0.3f);

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				ASSERT_THAT(IsNotNull(SystemClientHost));
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));

				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;

					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);

					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);

					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsNotNull(SystemController));
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(
						RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false)));
				}

				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;
				// One full loop → at least one crossing of the notify at 0.3s.
				for (int32 Step = 0; Step < 10; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}

				// Native virtual ran (the IsNativeNotifyHandler branch) and received a populated payload.
				ASSERT_THAT(IsTrue(UUAFNativeTestNotifyHandler::FireCount > 0));
				ASSERT_THAT(IsTrue(UUAFNativeTestNotifyHandler::bLastNotifyInstanceValid));

				SystemRef.Reset();
			});
	}

	// A native, inline handler resolves BoneLabel1 / BoneLabel2 off the payload's live evaluated pose
	// and asserts the two transforms differ. Exercises live-pose stash -> payload -> label resolve.
	TEST_METHOD(EndToEnd_NativeBoneLabel_TransformsResolveDistinct)
	{
		TestCommandBuilder
			.Do(TEXT("Native inline handler resolves BoneLabel1 / BoneLabel2 off the live pose; the two transforms differ"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				UUAFNativeBoneLabelTestHandler::FireCount = 0;
				UUAFNativeBoneLabelTestHandler::bHadPose = false;
				UUAFNativeBoneLabelTestHandler::bResolved1 = false;
				UUAFNativeBoneLabelTestHandler::bResolved2 = false;
				UUAFNativeBoneLabelTestHandler::Transform1 = FTransform::Identity;
				UUAFNativeBoneLabelTestHandler::Transform2 = FTransform::Identity;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				ASSERT_THAT(IsNotNull(Skeleton));

				UAbstractSkeletonLabelCollection* LabelCollection = LoadObject<UAbstractSkeletonLabelCollection>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelCollection.SkeletalCube_LabelCollection"));
				ASSERT_THAT(IsNotNull(LabelCollection));
				UAbstractSkeletonLabelBinding* LabelBinding = LoadObject<UAbstractSkeletonLabelBinding>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelBinding.SkeletalCube_LabelBinding"));
				ASSERT_THAT(IsNotNull(LabelBinding));


				auto MakeBinding = [LabelCollection](FName InLabelName) -> FUAFBoneTransformLabelBinding
				{
					FUAFBoneTransformLabelBinding Binding;
					for (const FUAFLabel& Label : LabelCollection->GetLabels())
					{
						if (Label.Label == InLabelName)
						{
							Binding.LabelReference = FUAFLabelReference(LabelCollection, Label.Guid);
							break;
						}
					}
					return Binding;
				};

				UUAFNativeBoneLabelTestHandler* HandlerCDO = GetMutableDefault<UUAFNativeBoneLabelTestHandler>();
				HandlerCDO->Binding1 = MakeBinding(TEXT("BoneLabel1"));
				HandlerCDO->Binding2 = MakeBinding(TEXT("BoneLabel2"));
				ASSERT_THAT(IsTrue(HandlerCDO->Binding1.LabelReference.IsValid()));
				ASSERT_THAT(IsTrue(HandlerCDO->Binding2.LabelReference.IsValid()));

				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFAnimNotify* Notify = NewObject<UUAFAnimNotify>(Sequence);
				ASSERT_THAT(IsNotNull(Notify));
				SetNotifyHandler(Notify, HandlerCDO);
				AddUAFNotifyToSequence(Sequence, Notify, /*Time=*/ 0.3f);

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				ASSERT_THAT(IsNotNull(SystemClientHost));
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));

				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;

					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);

					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);

					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsNotNull(SystemController));
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(
						RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false)));
				}

				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter, LabelBinding](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
					InCtx.AccessComponent<FUAFAbstractSkeletonBindingComponent>([LabelBinding](FUAFAbstractSkeletonBindingComponent& InBindingComp)
					{
						InBindingComp.SetLabelBinding(LabelBinding);
					});
				});

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;
				for (int32 Step = 0; Step < 10; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}

				// Fired inline with a live pose and resolved both labels...
				ASSERT_THAT(IsTrue(UUAFNativeBoneLabelTestHandler::FireCount > 0));
				ASSERT_THAT(IsTrue(UUAFNativeBoneLabelTestHandler::bHadPose));
				ASSERT_THAT(IsTrue(UUAFNativeBoneLabelTestHandler::bResolved1));
				ASSERT_THAT(IsTrue(UUAFNativeBoneLabelTestHandler::bResolved2));
				// ...into distinct transforms (BoneLabel1 may legitimately be identity, so assert only that they differ).
				ASSERT_THAT(IsFalse(UUAFNativeBoneLabelTestHandler::Transform1.Equals(UUAFNativeBoneLabelTestHandler::Transform2)));

				SystemRef.Reset();
			});
	}

	// A state-notify handler resolves bone labels off the live pose in HandleNotifyTick. A non-null live
	// pose (bHadPose) proves it ran inside the Run Node's inline drain (the pose is gone by end-of-tick).
	TEST_METHOD(EndToEnd_StateNotify_FiresInsideRunNode_AndReadsBoneLabel)
	{
		TestCommandBuilder
			.Do(TEXT("State notify handler resolves bone labels off the live pose inside the Run Node"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				UUAFNativeStateBoneLabelTestHandler::BeginCount = 0;
				UUAFNativeStateBoneLabelTestHandler::TickCount = 0;
				UUAFNativeStateBoneLabelTestHandler::EndCount = 0;
				UUAFNativeStateBoneLabelTestHandler::bHadPose = false;
				UUAFNativeStateBoneLabelTestHandler::bResolved1 = false;
				UUAFNativeStateBoneLabelTestHandler::bResolved2 = false;
				UUAFNativeStateBoneLabelTestHandler::Transform1 = FTransform::Identity;
				UUAFNativeStateBoneLabelTestHandler::Transform2 = FTransform::Identity;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				ASSERT_THAT(IsNotNull(Skeleton));

				UAbstractSkeletonLabelCollection* LabelCollection = LoadObject<UAbstractSkeletonLabelCollection>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelCollection.SkeletalCube_LabelCollection"));
				ASSERT_THAT(IsNotNull(LabelCollection));
				UAbstractSkeletonLabelBinding* LabelBinding = LoadObject<UAbstractSkeletonLabelBinding>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelBinding.SkeletalCube_LabelBinding"));
				ASSERT_THAT(IsNotNull(LabelBinding));


				auto MakeBinding = [LabelCollection](FName InLabelName) -> FUAFBoneTransformLabelBinding
				{
					FUAFBoneTransformLabelBinding Binding;
					for (const FUAFLabel& Label : LabelCollection->GetLabels())
					{
						if (Label.Label == InLabelName)
						{
							Binding.LabelReference = FUAFLabelReference(LabelCollection, Label.Guid);
							break;
						}
					}
					return Binding;
				};

				UUAFNativeStateBoneLabelTestHandler* HandlerCDO = GetMutableDefault<UUAFNativeStateBoneLabelTestHandler>();
				HandlerCDO->Binding1 = MakeBinding(TEXT("BoneLabel1"));
				HandlerCDO->Binding2 = MakeBinding(TEXT("BoneLabel2"));
				ASSERT_THAT(IsTrue(HandlerCDO->Binding1.LabelReference.IsValid()));
				ASSERT_THAT(IsTrue(HandlerCDO->Binding2.LabelReference.IsValid()));

				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFAnimNotifyState* StateNotify = NewObject<UUAFAnimNotifyState>(Sequence);
				ASSERT_THAT(IsNotNull(StateNotify));
				SetNotifyHandler(StateNotify, HandlerCDO);
				AddUAFNotifyStateToSequence(Sequence, StateNotify, /*Start=*/ 0.2f, /*Duration=*/ 0.5f);

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				ASSERT_THAT(IsNotNull(SystemClientHost));
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));

				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;

					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);

					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);

					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsNotNull(SystemController));
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(
						RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false)));
				}

				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter, LabelBinding](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
					InCtx.AccessComponent<FUAFAbstractSkeletonBindingComponent>([LabelBinding](FUAFAbstractSkeletonBindingComponent& InBindingComp)
					{
						InBindingComp.SetLabelBinding(LabelBinding);
					});
				});

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;
				for (int32 Step = 0; Step < 10; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}

				ASSERT_THAT(IsTrue(UUAFNativeStateBoneLabelTestHandler::BeginCount > 0));
				ASSERT_THAT(IsTrue(UUAFNativeStateBoneLabelTestHandler::TickCount > 0));
				// ...with a LIVE pose (proof it fired inside Execute, not at end-of-tick)...
				ASSERT_THAT(IsTrue(UUAFNativeStateBoneLabelTestHandler::bHadPose));
				ASSERT_THAT(IsTrue(UUAFNativeStateBoneLabelTestHandler::bResolved1));
				ASSERT_THAT(IsTrue(UUAFNativeStateBoneLabelTestHandler::bResolved2));
				ASSERT_THAT(IsFalse(UUAFNativeStateBoneLabelTestHandler::Transform1.Equals(UUAFNativeStateBoneLabelTestHandler::Transform2)));

				SystemRef.Reset();
			});
	}

	// The durable output-pose read: after Run Anim Node -> Write System Output, resolve BoneLabel1 /
	// BoneLabel2 off the RETAINED output pose (GetCurrentPose) and assert the two transforms differ.
	// This is the read a fire-and-forget effect uses to follow a bone after the anim tick.
	TEST_METHOD(EndToEnd_OutputPoseLabelRead_TransformsResolveDistinct)
	{
		TestCommandBuilder
			.Do(TEXT("BoneLabel1 / BoneLabel2 resolve distinctly off the retained output-component pose (post Write System Output)"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				ASSERT_THAT(IsNotNull(Skeleton));

				UAbstractSkeletonLabelCollection* LabelCollection = LoadObject<UAbstractSkeletonLabelCollection>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelCollection.SkeletalCube_LabelCollection"));
				ASSERT_THAT(IsNotNull(LabelCollection));
				UAbstractSkeletonLabelBinding* LabelBinding = LoadObject<UAbstractSkeletonLabelBinding>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelBinding.SkeletalCube_LabelBinding"));
				ASSERT_THAT(IsNotNull(LabelBinding));


				auto MakeBinding = [LabelCollection](FName InLabelName) -> FUAFBoneTransformLabelBinding
				{
					FUAFBoneTransformLabelBinding Binding;
					for (const FUAFLabel& Label : LabelCollection->GetLabels())
					{
						if (Label.Label == InLabelName)
						{
							Binding.LabelReference = FUAFLabelReference(LabelCollection, Label.Guid);
							break;
						}
					}
					return Binding;
				};
				const FUAFBoneTransformLabelBinding Binding1 = MakeBinding(TEXT("BoneLabel1"));
				const FUAFBoneTransformLabelBinding Binding2 = MakeBinding(TEXT("BoneLabel2"));
				ASSERT_THAT(IsTrue(Binding1.LabelReference.IsValid()));
				ASSERT_THAT(IsTrue(Binding2.LabelReference.IsValid()));

				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				ASSERT_THAT(IsNotNull(SystemClientHost));
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));
				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);
					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);
					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsNotNull(SystemController));
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(
						RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false)));
				}

				// Write System Output so the output component retains this frame's pose for the read.
				TArray<UEdGraphPin*> WriteFromPins;
				UEdGraphNode* WriteNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_UAFWriteSystemOutput::StaticStruct()->GetPathName(), WriteFromPins, FVector2f(600.0f, 0.0f));
				ASSERT_THAT(IsNotNull(WriteNode));

				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"),
					WriteNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					RunAnimNode->GetFName().ToString() + TEXT(".Result"),
					WriteNode->GetFName().ToString() + TEXT(".Value"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter, LabelBinding](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
					InCtx.AccessComponent<FUAFAbstractSkeletonBindingComponent>([LabelBinding](FUAFAbstractSkeletonBindingComponent& InBindingComp)
					{
						InBindingComp.SetLabelBinding(LabelBinding);
					});
				});

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;
				for (int32 Step = 0; Step < 3; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}

				// Resolve both labels off the RETAINED output pose and assert distinct.
				FTransform Transform1 = FTransform::Identity;
				FTransform Transform2 = FTransform::Identity;
				bool bResolved1 = false;
				bool bResolved2 = false;
				const UAbstractSkeletonLabelBinding* OutputLabelBinding = nullptr;
				SystemRef.ReadComponent<FUAFAbstractSkeletonBindingComponent>(
					[&OutputLabelBinding](TConstStructView<FUAFAbstractSkeletonBindingComponent> InView)
					{
						OutputLabelBinding = InView.Get().GetLabelBinding();
					});
				SystemRef.ReadComponent<FUAFSystemOutputComponent>(
					[&](TConstStructView<FUAFSystemOutputComponent> InView)
					{
						const FUAFSystemOutputComponent& Output = InView.Get();
						bResolved1 = UE::UAF::AbstractSkeleton::FUtils::GetComponentSpaceTransform(Binding1, OutputLabelBinding, &Output.GetCurrentPose(), Transform1);
						bResolved2 = UE::UAF::AbstractSkeleton::FUtils::GetComponentSpaceTransform(Binding2, OutputLabelBinding, &Output.GetCurrentPose(), Transform2);
					});

				ASSERT_THAT(IsTrue(bResolved1));
				ASSERT_THAT(IsTrue(bResolved2));
				ASSERT_THAT(IsFalse(Transform1.Equals(Transform2)));

				SystemRef.Reset();
			});
	}

	// Get UAF Label Value dispatch, EXPLICIT-SOURCE path: a FRigVMDispatch_GetUAFBoneTransformLabelValue
	// reading BoneLabel2 resolves against the Run Anim Node result fed to its InputBundle, and writes the
	// transform to an SV. Asserts it equals a direct GetCurrentPose() resolve of the same label, non-identity.
	TEST_METHOD(EndToEnd_GetUAFLabelValueDispatch_ResolvesBoneTransform)
	{
		TestCommandBuilder
			.Do(TEXT("Get UAF Label Value dispatch resolves a bone-transform label off the output pose"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				ASSERT_THAT(IsNotNull(Skeleton));

				UAbstractSkeletonLabelCollection* LabelCollection = LoadObject<UAbstractSkeletonLabelCollection>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelCollection.SkeletalCube_LabelCollection"));
				ASSERT_THAT(IsNotNull(LabelCollection));
				UAbstractSkeletonLabelBinding* LabelBinding = LoadObject<UAbstractSkeletonLabelBinding>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelBinding.SkeletalCube_LabelBinding"));
				ASSERT_THAT(IsNotNull(LabelBinding));

				// BoneLabel2 guid + binding for the expected-value cross-check.
				FGuid Label2Guid;
				FUAFBoneTransformLabelBinding ExpectedBinding;
				for (const FUAFLabel& Label : LabelCollection->GetLabels())
				{
					if (Label.Label == TEXT("BoneLabel2"))
					{
						Label2Guid = Label.Guid.Guid;
						ExpectedBinding.LabelReference = FUAFLabelReference(LabelCollection, Label.Guid);
						break;
					}
				}
				ASSERT_THAT(IsTrue(Label2Guid.IsValid()));

				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, 1.0f, 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = Cast<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_LabelDispatch")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<FTransform>(), TEXT("OutXform"),
					TEXT("(Rotation=(X=0,Y=0,Z=0,W=1),Translation=(X=0,Y=0,Z=0),Scale3D=(X=1,Y=1,Z=1))"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV)));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				ASSERT_THAT(IsNotNull(SystemClientHost));
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));
				URigVMController* Ctrl = SystemClientHost->GetController(SystemRigVMGraph);
				ASSERT_THAT(IsNotNull(Ctrl));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph, FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));
				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Base;
					Base.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = Base.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
					UE::UAF::FUAFAnimNodeDescEx Ex;
					Ex.SetBase(Base);
					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &Ex, nullptr, nullptr, PPF_None, nullptr);
					ASSERT_THAT(IsTrue(Ctrl->SetPinDefaultValue(RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false)));
				}
				TArray<UEdGraphPin*> WFromPins;
				UEdGraphNode* WriteNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph, FRigUnit_UAFWriteSystemOutput::StaticStruct()->GetPathName(), WFromPins, FVector2f(600.0f, 0.0f));
				ASSERT_THAT(IsNotNull(WriteNode));

				URigVMNode* DispatchNode = Ctrl->AddTemplateNode(FRigVMDispatch_GetUAFBoneTransformLabelValue().GetTemplateNotation(), FVector2D(1000.0, 0.0), FString(), false);
				ASSERT_THAT(IsNotNull(DispatchNode));
				URigVMPin* BindingPin = DispatchNode->FindPin(FRigVMDispatch_GetUAFLabelValue::BindingName.ToString());
				URigVMPin* ValuePin = DispatchNode->FindPin(FRigVMDispatch_GetUAFLabelValue::ValueName.ToString());
				ASSERT_THAT(IsNotNull(BindingPin));
				ASSERT_THAT(IsNotNull(ValuePin));
				FString BindingDefaultStr;
				FUAFBoneTransformLabelBinding::StaticStruct()->ExportText(BindingDefaultStr, &ExpectedBinding, nullptr, nullptr, PPF_None, nullptr);
				ASSERT_THAT(IsTrue(Ctrl->SetPinDefaultValue(BindingPin->GetPinPath(), BindingDefaultStr, true, false, false, false)));

				URigVMVariableNode* SetNode = AddVariableSetterNode(System, SystemRigVMGraph, TEXT("OutXform"), TEXT("FTransform"));
				ASSERT_THAT(IsNotNull(SetNode));

				// Exec: PrePhysics -> Run -> Write -> Dispatch -> Setter. Data: Run.Result -> Write.Value and
				// Dispatch.InputBundle (explicit pose source); Dispatch.Value -> Setter.Value.
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System, RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"), WriteNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System, RunAnimNode->GetFName().ToString() + TEXT(".Result"), WriteNode->GetFName().ToString() + TEXT(".Value"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(System, SystemRigVMGraph, RunAnimNode->GetFName().ToString() + TEXT(".Result"), DispatchNode->GetName() + TEXT(".") + FRigVMDispatch_GetUAFLabelValue::InputBundleName.ToString())));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(System, SystemRigVMGraph, WriteNode->GetFName().ToString() + TEXT(".ExecuteContext"), DispatchNode->GetName() + TEXT(".") + FRigVMDispatch_GetUAFLabelValue::ExecuteContextName.ToString())));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(System, SystemRigVMGraph, DispatchNode->GetName() + TEXT(".") + FRigVMDispatch_GetUAFLabelValue::ExecuteContextName.ToString(), SetNode->GetName() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(System, SystemRigVMGraph, DispatchNode->GetName() + TEXT(".") + FRigVMDispatch_GetUAFLabelValue::ValueName.ToString(), SetNode->GetName() + TEXT(".Value"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));
				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter, LabelBinding](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& O) { O.BindSystemOutputAdapter(Adapter); });
					InCtx.AccessComponent<FUAFAbstractSkeletonBindingComponent>([LabelBinding](FUAFAbstractSkeletonBindingComponent& B) { B.SetLabelBinding(LabelBinding); });
				});

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;
				for (int32 i = 0; i < 3; ++i)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}

				// Expected: direct resolve off the retained pose.
				FTransform Expected = FTransform::Identity;
				bool bExpectedResolved = false;
				const UAbstractSkeletonLabelBinding* RetainedLabelBinding = nullptr;
				SystemRef.ReadComponent<FUAFAbstractSkeletonBindingComponent>([&RetainedLabelBinding](TConstStructView<FUAFAbstractSkeletonBindingComponent> V)
				{
					RetainedLabelBinding = V.Get().GetLabelBinding();
				});
				SystemRef.ReadComponent<FUAFSystemOutputComponent>([&](TConstStructView<FUAFSystemOutputComponent> V)
				{
					const FUAFSystemOutputComponent& O = V.Get();
					bExpectedResolved = UE::UAF::AbstractSkeleton::FUtils::GetComponentSpaceTransform(ExpectedBinding, RetainedLabelBinding, &O.GetCurrentPose(), Expected);
				});
				ASSERT_THAT(IsTrue(bExpectedResolved));

				// Actual: what the dispatch wrote into the SV.
				FTransform Actual = FTransform::Identity;
				const FAnimNextVariableReference OutRef = FAnimNextVariableReference::FromName(TEXT("OutXform"), SV);
				SystemRef.DebugReadInternalVariable(OutRef, FAnimNextParamType::GetType<FTransform>(),
					[&Actual](TConstArrayView<uint8> InData) { if (InData.Num() >= sizeof(FTransform)) { FMemory::Memcpy(&Actual, InData.GetData(), sizeof(FTransform)); } });

				ASSERT_THAT(IsTrue(Actual.Equals(Expected)));
				ASSERT_THAT(IsFalse(Actual.Equals(FTransform::Identity)));

				SystemRef.Reset();
			});
	}

	// Get UAF Label Value dispatch, NOTIFY-HANDLER path: HandleNotify -> Get UAF Notify Value (exposes the
	// live pose as a value bundle) -> Get UAF Label Value (fed that bundle) -> Set OutXform. After the notify
	// fires, the SV is non-identity — proving the bridge sourced the live pose and the label resolved off it.
	TEST_METHOD(EndToEnd_GetUAFLabelValueDispatch_ResolvesBoneTransform_FromHandler)
	{
		TestCommandBuilder
			.Do(TEXT("Get UAF Label Value inside a notify handler resolves a bone label off the live pose fed by Get UAF Notify Value"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				ASSERT_THAT(IsNotNull(Skeleton));

				UAbstractSkeletonLabelCollection* LabelCollection = LoadObject<UAbstractSkeletonLabelCollection>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelCollection.SkeletalCube_LabelCollection"));
				ASSERT_THAT(IsNotNull(LabelCollection));
				UAbstractSkeletonLabelBinding* LabelBinding = LoadObject<UAbstractSkeletonLabelBinding>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelBinding.SkeletalCube_LabelBinding"));
				ASSERT_THAT(IsNotNull(LabelBinding));

				FUAFBoneTransformLabelBinding ExpectedBinding;
				for (const FUAFLabel& Label : LabelCollection->GetLabels())
				{
					if (Label.Label == TEXT("BoneLabel2"))
					{
						ExpectedBinding.LabelReference = FUAFLabelReference(LabelCollection, Label.Guid);
						break;
					}
				}
				ASSERT_THAT(IsTrue(ExpectedBinding.LabelReference.IsValid()));

				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, 1.0f, 30);
				ASSERT_THAT(IsNotNull(Sequence));

				// FTransform SV the dispatch writes into (default identity).
				UUAFSharedVariables* SV = Cast<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_LabelDispatchHandler")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<FTransform>(), TEXT("OutXform"),
					TEXT("(Rotation=(X=0,Y=0,Z=0,W=1),Translation=(X=0,Y=0,Z=0),Scale3D=(X=1,Y=1,Z=1))"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SV)));

				UAnimNextEventGraphEntry* HandlerGraphEntry = FindEventGraphEntry(Handler);
				ASSERT_THAT(IsNotNull(HandlerGraphEntry));
				URigVMGraph* HandlerEventGraph = GetGraphFromEntry(HandlerGraphEntry);
				ASSERT_THAT(IsNotNull(HandlerEventGraph));
				URigVMUnitNode* HandleNotifyNode = FindHandleNotifyEventNode(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandleNotifyNode));

				UUAFRigVMAssetEditorData* HandlerED = UE::UAF::UncookedOnly::FUtils::GetEditorData(Handler);
				URigVMController* HandlerCtrl = CastChecked<IRigVMClientHost>(HandlerED)->GetController(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandlerCtrl));

				// Get UAF Notify Value bridges the live evaluated pose into a value bundle.
				URigVMUnitNode* NotifyValueNode = HandlerCtrl->AddUnitNode(
					FRigUnit_UAFGetNotifyValueBundle::StaticStruct(), FRigVMStruct::ExecuteName, FVector2D(200.0, 0.0), FString(), false);
				ASSERT_THAT(IsNotNull(NotifyValueNode));

				// Binding = BoneLabel2; InputBundle fed by Get UAF Notify Value, so it resolves off the live pose.
				URigVMNode* DispatchNode = HandlerCtrl->AddTemplateNode(
					FRigVMDispatch_GetUAFBoneTransformLabelValue().GetTemplateNotation(), FVector2D(400.0, 0.0), FString(), false);
				ASSERT_THAT(IsNotNull(DispatchNode));
				URigVMPin* BindingPin = DispatchNode->FindPin(FRigVMDispatch_GetUAFLabelValue::BindingName.ToString());
				ASSERT_THAT(IsNotNull(BindingPin));
				FString BindingDefaultStr;
				FUAFBoneTransformLabelBinding::StaticStruct()->ExportText(BindingDefaultStr, &ExpectedBinding, nullptr, nullptr, PPF_None, nullptr);
				ASSERT_THAT(IsTrue(HandlerCtrl->SetPinDefaultValue(BindingPin->GetPinPath(), BindingDefaultStr, true, false, false, false)));

				URigVMVariableNode* SetNode = AddVariableSetterNode(Handler, HandlerEventGraph, TEXT("OutXform"), TEXT("FTransform"));
				ASSERT_THAT(IsNotNull(SetNode));

				// Exec: HandleNotify -> GetNotifyValue -> Dispatch -> Set. Data: GetNotifyValue.Value -> Dispatch.InputBundle; Dispatch.Value -> Set.Value.
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".ExecuteContext"),
					NotifyValueNode->GetName() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					NotifyValueNode->GetName() + TEXT(".ExecuteContext"),
					DispatchNode->GetName() + TEXT(".") + FRigVMDispatch_GetUAFLabelValue::ExecuteContextName.ToString())));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					DispatchNode->GetName() + TEXT(".") + FRigVMDispatch_GetUAFLabelValue::ExecuteContextName.ToString(),
					SetNode->GetName() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					NotifyValueNode->GetName() + TEXT(".Value"),
					DispatchNode->GetName() + TEXT(".") + FRigVMDispatch_GetUAFLabelValue::InputBundleName.ToString())));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					DispatchNode->GetName() + TEXT(".") + FRigVMDispatch_GetUAFLabelValue::ValueName.ToString(),
					SetNode->GetName() + TEXT(".Value"))));
				UUAFRigVMAssetLibrary::RecompileVM(Handler);

				UUAFAnimNotify* Notify = NewObject<UUAFAnimNotify>(Sequence);
				ASSERT_THAT(IsNotNull(Notify));
				SetNotifyHandler(Notify, Handler);
				AddUAFNotifyToSequence(Sequence, Notify, /*Time=*/ 0.3f);

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV)));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				ASSERT_THAT(IsNotNull(SystemClientHost));
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));
				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Base;
					Base.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = Base.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
					UE::UAF::FUAFAnimNodeDescEx Ex;
					Ex.SetBase(Base);
					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &Ex, nullptr, nullptr, PPF_None, nullptr);
					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsNotNull(SystemController));
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(
						RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false)));
				}
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));
				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter, LabelBinding](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& O) { O.BindSystemOutputAdapter(Adapter); });
					InCtx.AccessComponent<FUAFAbstractSkeletonBindingComponent>([LabelBinding](FUAFAbstractSkeletonBindingComponent& B) { B.SetLabelBinding(LabelBinding); });
				});

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;
				// One full loop → at least one crossing of the notify at 0.3s.
				for (int32 i = 0; i < 10; ++i)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}

				// Non-identity proves the bridge sourced the live pose and the label resolved off it (a failed
				// resolve leaves identity, the SV default — no vacuous pass).
				FTransform Actual = FTransform::Identity;
				const FAnimNextVariableReference OutRef = FAnimNextVariableReference::FromName(TEXT("OutXform"), SV);
				SystemRef.DebugReadInternalVariable(OutRef, FAnimNextParamType::GetType<FTransform>(),
					[&Actual](TConstArrayView<uint8> InData) { if (InData.Num() >= sizeof(FTransform)) { FMemory::Memcpy(&Actual, InData.GetData(), sizeof(FTransform)); } });

				ASSERT_THAT(IsFalse(Actual.Equals(FTransform::Identity)));

				SystemRef.Reset();
			});
	}

	// Three SVs with deliberately different intra-SV layouts drive four handlers covering intra-SV,
	// cross-SV-adjacent, cross-SV-non-contiguous, and a float accumulator. Outputs are seeded OPPOSITE
	// the expected value, so passing requires each handler to fire AND write the correct bundle offset.
	TEST_METHOD(EndToEnd_MultipleSVs_HandlersAcrossBundles_TwoStates)
	{
		TestCommandBuilder
			.Do(TEXT("Memory-layout E2E: 3 SVs (bool-only / transform+float+bool / 2xTransform+float+bool) + 4 handlers covering intra, cross-adjacent, cross-non-contiguous, and a float accumulator"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				ASSERT_THAT(IsNotNull(Skeleton));
				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				const FString IdentityXformLiteral = TEXT("(Rotation=(X=0,Y=0,Z=0,W=1),Translation=(X=0,Y=0,Z=0),Scale3D=(X=1,Y=1,Z=1))");

				auto MakeFactorySV = [&](const FString& InName) -> UUAFSharedVariables*
				{
					return CastChecked<UUAFSharedVariables>(
						UAFTestsUtilities::CreateFactoryObject(
							NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
							UUAFSharedVariables::StaticClass(),
							InName));
				};

				// SV_A: bool-only, trivial layout.
				UUAFSharedVariables* SV_A = MakeFactorySV(TEXT("SV_A"));
				ASSERT_THAT(IsNotNull(SV_A));
				UAFTestsUtilities::AddVariable(SV_A, FAnimNextParamType::GetType<bool>(), TEXT("Gate"),    TEXT("False"));
				UAFTestsUtilities::AddVariable(SV_A, FAnimNextParamType::GetType<bool>(), TEXT("OutBool"), TEXT("False"));
				UAFTestsUtilities::AddVariable(SV_A, FAnimNextParamType::GetType<bool>(), TEXT("Spacer"),  TEXT("False"));
				UUAFRigVMAssetLibrary::RecompileVM(SV_A);

				// SV_B: after size-sort, FTransform (64B) → float (4B) → bool (1B). Threshold 4.0 = H4's start.
				UUAFSharedVariables* SV_B = MakeFactorySV(TEXT("SV_B"));
				ASSERT_THAT(IsNotNull(SV_B));
				UAFTestsUtilities::AddVariable(SV_B, FAnimNextParamType::GetType<FTransform>(), TEXT("OutTransform"), IdentityXformLiteral);
				UAFTestsUtilities::AddVariable(SV_B, FAnimNextParamType::GetType<float>(),      TEXT("Threshold"),    TEXT("4.0"));
				UAFTestsUtilities::AddVariable(SV_B, FAnimNextParamType::GetType<bool>(),       TEXT("OutFlag"),      TEXT("False"));
				UUAFRigVMAssetLibrary::RecompileVM(SV_B);

				// SV_C: 2× FTransform, then float, then bool; OutBoolC sits at the deepest offset.
				UUAFSharedVariables* SV_C = MakeFactorySV(TEXT("SV_C"));
				ASSERT_THAT(IsNotNull(SV_C));
				UAFTestsUtilities::AddVariable(SV_C, FAnimNextParamType::GetType<FTransform>(), TEXT("XformA"),   IdentityXformLiteral);
				UAFTestsUtilities::AddVariable(SV_C, FAnimNextParamType::GetType<FTransform>(), TEXT("XformB"),   IdentityXformLiteral);
				UAFTestsUtilities::AddVariable(SV_C, FAnimNextParamType::GetType<float>(),      TEXT("Scale"),    TEXT("0.0"));
				UAFTestsUtilities::AddVariable(SV_C, FAnimNextParamType::GetType<bool>(),       TEXT("OutBoolC"), TEXT("False"));
				UUAFRigVMAssetLibrary::RecompileVM(SV_C);

				// Bool-copy handler: reads SrcVar, writes DstVar; references only the SVs it needs.
				auto MakeBoolCopyHandler = [&](const TArray<UUAFSharedVariables*>& Refs, FName InSrcVar, FName InDstVar) -> UUAFNotifyHandler*
				{
					UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
					check(Handler);
					for (UUAFSharedVariables* SV : Refs)
					{
						UAFTestsUtilities::AddSharedVariables(Handler, SV);
					}
					UAnimNextEventGraphEntry* EG = FindEventGraphEntry(Handler);
					URigVMGraph* Graph = GetGraphFromEntry(EG);
					URigVMUnitNode* EventNode = FindHandleNotifyEventNode(Graph);

					URigVMVariableNode* GetSrc = UAFTestsUtilities::AddVariableGetterNode(Handler, Graph, InSrcVar, TEXT("bool"));
					URigVMVariableNode* SetDst = AddVariableSetterNode(Handler, Graph, InDstVar, TEXT("bool"));

					UAFTestsUtilities::LinkPinsInGraph(Handler, Graph,
						EventNode->GetName() + TEXT(".ExecuteContext"),
						SetDst->GetName() + TEXT(".ExecuteContext"));
					UAFTestsUtilities::LinkPinsInGraph(Handler, Graph,
						GetSrc->GetName() + TEXT(".Value"),
						SetDst->GetName() + TEXT(".Value"));
					UUAFRigVMAssetLibrary::RecompileVM(Handler);
					return Handler;
				};

				// H1: intra-SV (SV_A::Gate → SV_A::OutBool).
				UUAFNotifyHandler* H1 = MakeBoolCopyHandler({ SV_A }, TEXT("Gate"), TEXT("OutBool"));
				ASSERT_THAT(IsNotNull(H1));
				// H2: cross-SV adjacent (SV_A::Gate → SV_B::OutFlag).
				UUAFNotifyHandler* H2 = MakeBoolCopyHandler({ SV_A, SV_B }, TEXT("Gate"), TEXT("OutFlag"));
				ASSERT_THAT(IsNotNull(H2));
				// H3: cross-SV NON-CONTIGUOUS (refs SV_A + SV_C, skipping SV_B in the host's bundle list).
				UUAFNotifyHandler* H3 = MakeBoolCopyHandler({ SV_A, SV_C }, TEXT("Gate"), TEXT("OutBoolC"));
				ASSERT_THAT(IsNotNull(H3));

				// H4: float accumulator (SV_B::Threshold -= 0.5 per fire).
				UUAFNotifyHandler* H4 = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(H4));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(H4, SV_B)));
				{
					UAnimNextEventGraphEntry* EG = FindEventGraphEntry(H4);
					ASSERT_THAT(IsNotNull(EG));
					URigVMGraph* Graph = GetGraphFromEntry(EG);
					ASSERT_THAT(IsNotNull(Graph));
					URigVMUnitNode* EventNode = FindHandleNotifyEventNode(Graph);
					ASSERT_THAT(IsNotNull(EventNode));

					URigVMVariableNode* GetThreshold = UAFTestsUtilities::AddVariableGetterNode(H4, Graph, TEXT("Threshold"), TEXT("float"));
					ASSERT_THAT(IsNotNull(GetThreshold));
					URigVMVariableNode* SetThreshold = AddVariableSetterNode(H4, Graph, TEXT("Threshold"), TEXT("float"));
					ASSERT_THAT(IsNotNull(SetThreshold));

					UUAFRigVMAssetEditorData* H4ED = UE::UAF::UncookedOnly::FUtils::GetEditorData(H4);
					URigVMController* H4Controller = CastChecked<IRigVMClientHost>(H4ED)->GetController(Graph);
					ASSERT_THAT(IsNotNull(H4Controller));
					URigVMUnitNode* SubNode = H4Controller->AddUnitNode(
						FRigVMFunction_MathFloatSub::StaticStruct(),
						TEXT("Execute"),
						FVector2D(200.0, 0.0),
						FString(),
						/*bSetupUndoRedo=*/ true);
					ASSERT_THAT(IsNotNull(SubNode));
					ASSERT_THAT(IsTrue(H4Controller->SetPinDefaultValue(SubNode->GetName() + TEXT(".B"), TEXT("0.5"), false, true, false, false)));

					UAFTestsUtilities::LinkPinsInGraph(H4, Graph,
						EventNode->GetName() + TEXT(".ExecuteContext"),
						SetThreshold->GetName() + TEXT(".ExecuteContext"));
					UAFTestsUtilities::LinkPinsInGraph(H4, Graph,
						GetThreshold->GetName() + TEXT(".Value"),
						SubNode->GetName() + TEXT(".A"));
					UAFTestsUtilities::LinkPinsInGraph(H4, Graph,
						SubNode->GetName() + TEXT(".Result"),
						SetThreshold->GetName() + TEXT(".Value"));
					UUAFRigVMAssetLibrary::RecompileVM(H4);
				}

				// Handler is per-class, so each of the four handlers gets its own notify class.
				auto PlaceNotify = [&](TSubclassOf<UUAFAnimNotify> InClass, UUAFNotifyHandler* InHandler, float InTime)
				{
					UUAFAnimNotify* Notify = NewObject<UUAFAnimNotify>(Sequence, InClass);
					SetNotifyHandler(Notify, InHandler);
					AddUAFNotifyToSequence(Sequence, Notify, InTime);
				};
				PlaceNotify(UUAFTestNotifyA::StaticClass(), H1, 0.1f);
				PlaceNotify(UUAFTestNotifyB::StaticClass(), H2, 0.3f);
				PlaceNotify(UUAFTestNotifyC::StaticClass(), H3, 0.5f);
				PlaceNotify(UUAFTestNotifyD::StaticClass(), H4, 0.7f);

				// System references all three SVs in order [SV_A, SV_B, SV_C].
				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSystemFactory>(GetTransientPackage()),
						UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV_A)));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV_B)));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV_C)));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				ASSERT_THAT(IsNotNull(SystemClientHost));
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));

				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;

					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);

					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);

					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsNotNull(SystemController));
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(
						RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"),
						DefaultValue, true, true, false, false)));
				}

				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));

				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));

				UE::UAF::FSystemReference SystemRef(
					FUAFSystemFactoryAsset_System(System),
					World,
					EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference GateRef      = FAnimNextVariableReference::FromName(TEXT("Gate"),      SV_A);
				const FAnimNextVariableReference OutBoolRef   = FAnimNextVariableReference::FromName(TEXT("OutBool"),   SV_A);
				const FAnimNextVariableReference OutFlagRef   = FAnimNextVariableReference::FromName(TEXT("OutFlag"),   SV_B);
				const FAnimNextVariableReference OutBoolCRef  = FAnimNextVariableReference::FromName(TEXT("OutBoolC"),  SV_C);
				const FAnimNextVariableReference ThresholdRef = FAnimNextVariableReference::FromName(TEXT("Threshold"), SV_B);

				auto SetBoolVia = [&](const FAnimNextVariableReference& InRef, bool InValue)
				{
					uint8 Buf = InValue ? 1 : 0;
					return SystemRef.DebugWriteInternalVariable(InRef, FAnimNextParamType::GetType<bool>(), [&Buf](TArrayView<uint8> InData) { InData[0] = Buf; }) == EPropertyBagResult::Success;
				};
				auto GetBoolVia = [&](const FAnimNextVariableReference& InRef)
				{
					uint8 Buf = 0;
					SystemRef.DebugReadInternalVariable(InRef, FAnimNextParamType::GetType<bool>(),
						[&Buf](TConstArrayView<uint8> InData) { if (InData.Num() > 0) Buf = InData[0]; });
					return Buf != 0; //-V547
				};
				auto GetFloatVia = [&](const FAnimNextVariableReference& InRef)
				{
					float V = 0.f;
					SystemRef.DebugReadInternalVariable(InRef, FAnimNextParamType::GetType<float>(),
						[&V](TConstArrayView<uint8> InData) { if (InData.Num() == sizeof(float)) FMemory::Memcpy(&V, InData.GetData(), sizeof(float)); });
					return V;
				};

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				// Gate=true; bool outputs seeded false; Threshold 4.0 → 3.5 after one H4 fire.
				ASSERT_THAT(IsTrue(SetBoolVia(OutBoolRef,  false)));
				ASSERT_THAT(IsTrue(SetBoolVia(OutFlagRef,  false)));
				ASSERT_THAT(IsTrue(SetBoolVia(OutBoolCRef, false)));
				ASSERT_THAT(IsTrue(SetBoolVia(GateRef,     true)));
				for (int32 Step = 0; Step < 10; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}
				ASSERT_THAT(IsTrue(GetBoolVia(OutBoolRef)));    // H1 intra-SV
				ASSERT_THAT(IsTrue(GetBoolVia(OutFlagRef)));    // H2 cross-SV adjacent
				ASSERT_THAT(IsTrue(GetBoolVia(OutBoolCRef)));   // H3 cross-SV non-contiguous
				ASSERT_THAT(IsNear(GetFloatVia(ThresholdRef), 3.5f, 1e-4f));  // H4 float accumulator

				// Gate=false; bool outputs seeded true; Threshold 3.5 → 3.0.
				ASSERT_THAT(IsTrue(SetBoolVia(OutBoolRef,  true)));
				ASSERT_THAT(IsTrue(SetBoolVia(OutFlagRef,  true)));
				ASSERT_THAT(IsTrue(SetBoolVia(OutBoolCRef, true)));
				ASSERT_THAT(IsTrue(SetBoolVia(GateRef,     false)));
				for (int32 Step = 0; Step < 10; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}
				ASSERT_THAT(IsFalse(GetBoolVia(OutBoolRef)));   // H1
				ASSERT_THAT(IsFalse(GetBoolVia(OutFlagRef)));   // H2
				ASSERT_THAT(IsFalse(GetBoolVia(OutBoolCRef)));  // H3
				ASSERT_THAT(IsNear(GetFloatVia(ThresholdRef), 3.0f, 1e-4f));  // H4

				SystemRef.Reset();
			});
	}

	// Two notify instances with DIFFERENT TestFlag values; the handler reads each via reflection and
	// writes it to an SV, which must transition true → false → true across the two fires.
	TEST_METHOD(EndToEnd_PerInstanceParameterValues_TwoInstancesWithDifferentFlags)
	{
		TestCommandBuilder
			.Do(TEXT("Per-instance parameter delivery (5c): two notify instances with different bool TestFlag → SV transitions true → false → true"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(),
						TEXT("SV_ParamTest")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(), TEXT("ObservedFlag"), TEXT("True"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				Handler->SetNotifyClass(UUAFNotifyPipelineParamTestNotify::StaticClass());
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SV)));

				UAnimNextEventGraphEntry* HandlerGraphEntry = FindEventGraphEntry(Handler);
				ASSERT_THAT(IsNotNull(HandlerGraphEntry));
				URigVMGraph* HandlerEventGraph = GetGraphFromEntry(HandlerGraphEntry);
				ASSERT_THAT(IsNotNull(HandlerEventGraph));
				URigVMUnitNode* HandleNotifyNode = FindHandleNotifyEventNode(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandleNotifyNode));

				UUAFRigVMAssetEditorData* HandlerED = UE::UAF::UncookedOnly::FUtils::GetEditorData(Handler);
				URigVMController* HandlerController = CastChecked<IRigVMClientHost>(HandlerED)->GetController(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandlerController));

				// GetObjectProperty reads TestFlag off the per-fire instance (HandleNotify.Payload.NotifyInstance).
				URigVMNode* GetTestFlagNode = AddGetObjectPropertyDispatch(
					HandlerController, UUAFNotifyPipelineParamTestNotify::StaticClass(),
					TEXT("TestFlag"), TEXT("bool"), FVector2D(400.0f, 0.0f));
				ASSERT_THAT(IsNotNull(GetTestFlagNode));

				URigVMVariableNode* SetObservedNode = AddVariableSetterNode(Handler, HandlerEventGraph, TEXT("ObservedFlag"), TEXT("bool"));
				ASSERT_THAT(IsNotNull(SetObservedNode));

				// Exec: HandleNotify → SetVariable. Data: Payload.NotifyInstance → GetObjectProperty.Object → SetVariable.Value.
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".ExecuteContext"),
					SetObservedNode->GetName() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".Payload.NotifyInstance"),
					GetTestFlagNode->GetName() + TEXT(".") + FRigVMDispatch_GetObjectProperty::ObjectName.ToString())));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					GetTestFlagNode->GetName() + TEXT(".") + FRigVMDispatch_GetObjectProperty::ValueName.ToString(),
					SetObservedNode->GetName() + TEXT(".Value"))));
				UUAFRigVMAssetLibrary::RecompileVM(Handler);

				// Two instances with DIFFERENT TestFlag values (a plain UPROPERTY on each notify).
				auto PlaceNotifyWithFlag = [&](float InTime, bool InFlag)
				{
					UUAFNotifyPipelineParamTestNotify* Notify = NewObject<UUAFNotifyPipelineParamTestNotify>(Sequence);
					SetNotifyHandler(Notify, Handler);
					Notify->TestFlag = InFlag;
					AddUAFNotifyToSequence(Sequence, Notify, InTime);
				};
				PlaceNotifyWithFlag(0.2f, false);
				PlaceNotifyWithFlag(0.6f, true);

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSystemFactory>(GetTransientPackage()),
						UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV)));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));

				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;

					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);

					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);

					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(
						RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"),
						DefaultValue, true, true, false, false)));
				}

				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				UE::UAF::FSystemReference SystemRef(
					FUAFSystemFactoryAsset_System(System),
					World,
					EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				// ObservedFlag starts true (SV default).
				const FAnimNextVariableReference ObservedRef = FAnimNextVariableReference::FromName(TEXT("ObservedFlag"), SV);
				auto GetObservedBool = [&]()
				{
					uint8 Buf = 0;
					SystemRef.DebugReadInternalVariable(ObservedRef, FAnimNextParamType::GetType<bool>(),
						[&Buf](TConstArrayView<uint8> InData) { if (InData.Num() > 0) Buf = InData[0]; });
					return Buf != 0; //-V547
				};

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				ASSERT_THAT(IsTrue(GetObservedBool()));

				// Tick past instance A (TestFlag=false) → handler wrote false.
				for (int32 Step = 0; Step < 3; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}
				ASSERT_THAT(IsFalse(GetObservedBool()));

				// Tick past instance B (TestFlag=true) → handler wrote true.
				for (int32 Step = 0; Step < 4; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}
				ASSERT_THAT(IsTrue(GetObservedBool()));

				SystemRef.Reset();
			});
	}

	// State-notify analogue of EndToEnd_PerInstanceParameterValues_TwoInstancesWithDifferentFlags. The
	// handler responds via HandleNotifyTick, which must deliver the per-fire instance in Payload.NotifyInstance.
	TEST_METHOD(EndToEnd_PerInstanceParameterValues_StateNotify_Tick)
	{
		TestCommandBuilder
			.Do(TEXT("State-notify Tick per-instance delivery: two state-notify placements with different TestFlag → SV transitions true → false → true"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(),
						TEXT("SV_StateParamTest")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(), TEXT("ObservedFlag"), TEXT("True"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				Handler->SetNotifyClass(UUAFNotifyPipelineParamTestNotifyState::StaticClass());
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SV)));

				UAnimNextEventGraphEntry* HandlerGraphEntry = FindEventGraphEntry(Handler);
				ASSERT_THAT(IsNotNull(HandlerGraphEntry));
				URigVMGraph* HandlerEventGraph = GetGraphFromEntry(HandlerGraphEntry);
				ASSERT_THAT(IsNotNull(HandlerEventGraph));
				URigVMUnitNode* HandleTickNode = FindHandleNotifyTickEventNode(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandleTickNode));

				UUAFRigVMAssetEditorData* HandlerED = UE::UAF::UncookedOnly::FUtils::GetEditorData(Handler);
				URigVMController* HandlerController = CastChecked<IRigVMClientHost>(HandlerED)->GetController(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandlerController));

				// GetObjectProperty reads TestFlag off the per-fire instance (HandleNotifyTick.Payload.NotifyInstance).
				URigVMNode* GetTestFlagNode = AddGetObjectPropertyDispatch(
					HandlerController, UUAFNotifyPipelineParamTestNotifyState::StaticClass(),
					TEXT("TestFlag"), TEXT("bool"), FVector2D(400.0f, 0.0f));
				ASSERT_THAT(IsNotNull(GetTestFlagNode));

				URigVMVariableNode* SetObservedNode = AddVariableSetterNode(Handler, HandlerEventGraph, TEXT("ObservedFlag"), TEXT("bool"));
				ASSERT_THAT(IsNotNull(SetObservedNode));

				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleTickNode->GetName() + TEXT(".ExecuteContext"),
					SetObservedNode->GetName() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleTickNode->GetName() + TEXT(".Payload.NotifyInstance"),
					GetTestFlagNode->GetName() + TEXT(".") + FRigVMDispatch_GetObjectProperty::ObjectName.ToString())));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					GetTestFlagNode->GetName() + TEXT(".") + FRigVMDispatch_GetObjectProperty::ValueName.ToString(),
					SetObservedNode->GetName() + TEXT(".Value"))));
				UUAFRigVMAssetLibrary::RecompileVM(Handler);

				// Two non-overlapping spans: A [0.10,0.35] TestFlag=false, B [0.55,0.80] TestFlag=true.
				auto PlaceStateWithFlag = [&](float InStart, float InDuration, bool InFlag)
				{
					UUAFNotifyPipelineParamTestNotifyState* StateNotify = NewObject<UUAFNotifyPipelineParamTestNotifyState>(Sequence);
					SetNotifyHandler(StateNotify, Handler);
					StateNotify->TestFlag = InFlag;
					AddUAFNotifyStateToSequence(Sequence, StateNotify, InStart, InDuration);
				};
				PlaceStateWithFlag(0.10f, 0.25f, false);
				PlaceStateWithFlag(0.55f, 0.25f, true);

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSystemFactory>(GetTransientPackage()),
						UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV)));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));

				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;

					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);

					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);

					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(
						RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"),
						DefaultValue, true, true, false, false)));
				}

				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				UE::UAF::FSystemReference SystemRef(
					FUAFSystemFactoryAsset_System(System),
					World,
					EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference ObservedRef = FAnimNextVariableReference::FromName(TEXT("ObservedFlag"), SV);
				auto GetObservedBool = [&]()
				{
					uint8 Buf = 0;
					SystemRef.DebugReadInternalVariable(ObservedRef, FAnimNextParamType::GetType<bool>(),
						[&Buf](TConstArrayView<uint8> InData) { if (InData.Num() > 0) Buf = InData[0]; });
					return Buf != 0; //-V547
				};

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				ASSERT_THAT(IsTrue(GetObservedBool()));

				// Tick inside span A (TestFlag=false) → Tick writes false.
				for (int32 Step = 0; Step < 3; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}
				ASSERT_THAT(IsFalse(GetObservedBool()));

				// Tick inside span B (TestFlag=true) → Tick writes true.
				for (int32 Step = 0; Step < 4; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}
				ASSERT_THAT(IsTrue(GetObservedBool()));

				SystemRef.Reset();
			});
	}

	// A direct wire from an event node's output sub-pin (Payload.NotifyStartTime) into another node's
	// input compiles and runs: the dispatcher-set payload value flows into the handler's SV write.
	TEST_METHOD(EndToEnd_DirectEventOutputWire_PayloadNotifyStartTime)
	{
		TestCommandBuilder
			.Do(TEXT("Direct event-output → other-node-input wire: HandleNotify.Payload.NotifyStartTime → SetVariable.Value"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(),
						TEXT("SV_DirectEventWire")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<float>(), TEXT("ObservedTime"), TEXT("0.0"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SV)));

				UAnimNextEventGraphEntry* HandlerGraphEntry = FindEventGraphEntry(Handler);
				ASSERT_THAT(IsNotNull(HandlerGraphEntry));
				URigVMGraph* HandlerEventGraph = GetGraphFromEntry(HandlerGraphEntry);
				ASSERT_THAT(IsNotNull(HandlerEventGraph));
				URigVMUnitNode* HandleNotifyNode = FindHandleNotifyEventNode(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandleNotifyNode));

				URigVMVariableNode* SetObservedNode = AddVariableSetterNode(Handler, HandlerEventGraph, TEXT("ObservedTime"), TEXT("float"));
				ASSERT_THAT(IsNotNull(SetObservedNode));

				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".ExecuteContext"),
					SetObservedNode->GetName() + TEXT(".ExecuteContext"))));
				// The key wire: event sub-pin → variable-set value.
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".Payload.NotifyStartTime"),
					SetObservedNode->GetName() + TEXT(".Value"))));
				UUAFRigVMAssetLibrary::RecompileVM(Handler);

				// Notify at t=0.4 → dispatcher sets Payload.NotifyStartTime = 0.4.
				UUAFAnimNotify* Notify = NewObject<UUAFAnimNotify>(Sequence);
				SetNotifyHandler(Notify, Handler);
				AddUAFNotifyToSequence(Sequence, Notify, /*Time=*/ 0.4f);

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSystemFactory>(GetTransientPackage()),
						UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV)));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));

				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;

					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);

					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);

					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(
						RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"),
						DefaultValue, true, true, false, false)));
				}

				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				UE::UAF::FSystemReference SystemRef(
					FUAFSystemFactoryAsset_System(System),
					World,
					EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference ObservedRef = FAnimNextVariableReference::FromName(TEXT("ObservedTime"), SV);
				auto GetObservedFloat = [&]()
				{
					float Out = 0.0f;
					SystemRef.DebugReadInternalVariable(ObservedRef, FAnimNextParamType::GetType<float>(),
						[&Out](TConstArrayView<uint8> InData)
						{
							if (InData.Num() >= sizeof(float)) { FMemory::Memcpy(&Out, InData.GetData(), sizeof(float)); }
						});
					return Out;
				};

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				ASSERT_THAT(IsNear(GetObservedFloat(), 0.0f, 1e-4f));

				// Tick past t=0.4.
				for (int32 Step = 0; Step < 5; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}

				// ObservedTime should equal Payload.NotifyStartTime ≈ 0.4 (the placement time).
				ASSERT_THAT(IsNear(GetObservedFloat(), 0.4f, 1e-3f));

				SystemRef.Reset();
			});
	}

	// Per-notify-instance parameter pins are emitted on the event node itself via the NotifyParameters
	// trait. Wire its TestFlag output sub-pin into SetVariable.Value and verify each instance's value
	// reaches ObservedFlag in turn (only TestFlag is emitted, not inherited UAnimNotify properties).
	TEST_METHOD(EndToEnd_TraitHostNotifyParameters_TwoInstancesWithDifferentFlags)
	{
		TestCommandBuilder
			.Do(TEXT("Trait-host on event node: TestFlag output pin carries each placement's per-instance value through to ObservedFlag SV"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(),
						TEXT("SV_TraitHost")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(), TEXT("ObservedFlag"), TEXT("True"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				Handler->SetNotifyClass(UUAFNotifyPipelineParamTestNotify::StaticClass());
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SV)));

				UAnimNextEventGraphEntry* HandlerGraphEntry = FindEventGraphEntry(Handler);
				ASSERT_THAT(IsNotNull(HandlerGraphEntry));
				URigVMGraph* HandlerEventGraph = GetGraphFromEntry(HandlerGraphEntry);
				ASSERT_THAT(IsNotNull(HandlerEventGraph));
				URigVMUnitNode* HandleNotifyNode = FindHandleNotifyEventNode(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandleNotifyNode));

				UUAFRigVMAssetEditorData* HandlerED = UE::UAF::UncookedOnly::FUtils::GetEditorData(Handler);
				URigVMController* HandlerController = CastChecked<IRigVMClientHost>(HandlerED)->GetController(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandlerController));

				URigVMVariableNode* SetObservedNode = AddVariableSetterNode(Handler, HandlerEventGraph, TEXT("ObservedFlag"), TEXT("bool"));
				ASSERT_THAT(IsNotNull(SetObservedNode));

				// Compile to attach the trait, emitting TestFlag as a sub-pin under the NotifyParameters register.
				UUAFRigVMAssetLibrary::RecompileVM(Handler);

				// Exec: event → SetVariable. The event's Execute body writes TestFlag's work memory before consumers read it.
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".ExecuteContext"),
					SetObservedNode->GetName() + TEXT(".ExecuteContext"))));

				// The trait's TestFlag output is a sub-pin under the NotifyParameters register.
				URigVMPin* TraitPin = HandleNotifyNode->FindPin(TEXT("NotifyParameters"));
				ASSERT_THAT(IsNotNull(TraitPin));
				URigVMPin* TestFlagPin = TraitPin->FindSubPin(TEXT("TestFlag"));
				ASSERT_THAT(IsNotNull(TestFlagPin));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					TestFlagPin->GetPinPath(),
					SetObservedNode->GetName() + TEXT(".Value"))));
				UUAFRigVMAssetLibrary::RecompileVM(Handler);

				auto PlaceNotifyWithFlag = [&](float InTime, bool InFlag)
				{
					UUAFNotifyPipelineParamTestNotify* Notify = NewObject<UUAFNotifyPipelineParamTestNotify>(Sequence);
					SetNotifyHandler(Notify, Handler);
					Notify->TestFlag = InFlag;
					AddUAFNotifyToSequence(Sequence, Notify, InTime);
				};
				PlaceNotifyWithFlag(0.2f, false);
				PlaceNotifyWithFlag(0.6f, true);

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSystemFactory>(GetTransientPackage()),
						UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV)));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
					FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));

				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;

					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);

					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);

					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(
						RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"),
						DefaultValue, true, true, false, false)));
				}

				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System,
					TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
					RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				UE::UAF::FSystemReference SystemRef(
					FUAFSystemFactoryAsset_System(System),
					World,
					EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));

				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference ObservedRef = FAnimNextVariableReference::FromName(TEXT("ObservedFlag"), SV);
				auto GetObservedBool = [&]()
				{
					uint8 Buf = 0;
					SystemRef.DebugReadInternalVariable(ObservedRef, FAnimNextParamType::GetType<bool>(),
						[&Buf](TConstArrayView<uint8> InData) { if (InData.Num() > 0) Buf = InData[0]; });
					return Buf != 0; //-V547
				};

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				ASSERT_THAT(IsTrue(GetObservedBool()));

				for (int32 Step = 0; Step < 3; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}
				ASSERT_THAT(IsFalse(GetObservedBool()));

				for (int32 Step = 0; Step < 4; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}
				ASSERT_THAT(IsTrue(GetObservedBool()));

				SystemRef.Reset();
			});
	}

	// Wiring the trait's TestFlag output into a Print node's wildcard Value pin (+ exec) must compile
	// cleanly without an AST cycle/deadlock. Only the clean compile matters; the print output is irrelevant.
	TEST_METHOD(EndToEnd_TraitHostNotifyParameters_PrintNode_Compiles)
	{
		TestCommandBuilder
			.Do(TEXT("Trait-host TestFlag → Print.Value wire compiles without AST cycle/deadlock"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				Handler->SetNotifyClass(UUAFNotifyPipelineParamTestNotify::StaticClass());

				UAnimNextEventGraphEntry* HandlerGraphEntry = FindEventGraphEntry(Handler);
				ASSERT_THAT(IsNotNull(HandlerGraphEntry));
				URigVMGraph* HandlerEventGraph = GetGraphFromEntry(HandlerGraphEntry);
				ASSERT_THAT(IsNotNull(HandlerEventGraph));
				URigVMUnitNode* HandleNotifyNode = FindHandleNotifyEventNode(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandleNotifyNode));

				UUAFRigVMAssetEditorData* HandlerED = UE::UAF::UncookedOnly::FUtils::GetEditorData(Handler);
				URigVMController* HandlerController = CastChecked<IRigVMClientHost>(HandlerED)->GetController(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandlerController));

				// Compile so the TestFlag pin exists on the event node.
				UUAFRigVMAssetLibrary::RecompileVM(Handler);

				// Add a Print node and resolve its Value wildcard to bool before wiring.
				URigVMNode* PrintNode = HandlerController->AddTemplateNode(
					FRigVMDispatch_Print().GetTemplateNotation(),
					FVector2D(800.0f, 0.0f), FString(), /*bSetupUndoRedo=*/ false);
				ASSERT_THAT(IsNotNull(PrintNode));

				// FRigVMDispatch_Print::ValueName is protected; use the literal name.
				URigVMPin* PrintValuePin = PrintNode->FindPin(TEXT("Value"));
				ASSERT_THAT(IsNotNull(PrintValuePin));
				const TRigVMTypeIndex BoolTypeIndex = FRigVMRegistry::Get().GetTypeIndex(TEXT("bool"), nullptr);
				ASSERT_THAT(IsTrue(BoolTypeIndex != INDEX_NONE));
				ASSERT_THAT(IsTrue(HandlerController->ResolveWildCardPin(PrintValuePin->GetPinPath(), BoolTypeIndex, /*bSetupUndoRedo=*/ false)));

				// The trait's TestFlag output is a sub-pin under the NotifyParameters register.
				URigVMPin* TraitPin = HandleNotifyNode->FindPin(TEXT("NotifyParameters"));
				ASSERT_THAT(IsNotNull(TraitPin));
				URigVMPin* TestFlagPin = TraitPin->FindSubPin(TEXT("TestFlag"));
				ASSERT_THAT(IsNotNull(TestFlagPin));

				// Wire exec then data; both should succeed without a cycle warning.
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".ExecuteContext"),
					PrintNode->GetName() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					TestFlagPin->GetPinPath(),
					PrintNode->GetName() + TEXT(".Value"))));

				// Recompile to verify the graph compiles end-to-end.
				UUAFRigVMAssetLibrary::RecompileVM(Handler);
			});
	}

	// No real cycle (data path Event→Add→Print, exec path Event→Print), but wiring the links exec-first
	// can trip a false-positive "Cycles are not allowed" in CanLink. Both this and the _DataFirst
	// sibling target the same three-link end-state; all three links must succeed.
	TEST_METHOD(OrderDependentCycleWarning_ExecFirst_ReprosFalseCycle)
	{
		TestCommandBuilder
			.Do(TEXT("Wire order (Event.Exec→Print.Exec, Add.Result→Print.Value, Event.Payload.NotifyTotalDuration→Add.A) should NOT raise a cycle warning"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;

				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));

				UAnimNextEventGraphEntry* HandlerGraphEntry = FindEventGraphEntry(Handler);
				ASSERT_THAT(IsNotNull(HandlerGraphEntry));
				URigVMGraph* HandlerEventGraph = GetGraphFromEntry(HandlerGraphEntry);
				ASSERT_THAT(IsNotNull(HandlerEventGraph));
				URigVMUnitNode* HandleNotifyNode = FindHandleNotifyEventNode(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandleNotifyNode));

				UUAFRigVMAssetEditorData* HandlerED = UE::UAF::UncookedOnly::FUtils::GetEditorData(Handler);
				URigVMController* HandlerController = CastChecked<IRigVMClientHost>(HandlerED)->GetController(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandlerController));

				URigVMUnitNode* AddNode = HandlerController->AddUnitNode(
					FRigVMFunction_MathFloatAdd::StaticStruct(),
					TEXT("Execute"),
					FVector2D(400.0f, 0.0f),
					FString(),
					/*bSetupUndoRedo=*/ false);
				ASSERT_THAT(IsNotNull(AddNode));

				// Print dispatch with Value wildcard resolved to float to match Add.Result.
				URigVMNode* PrintNode = HandlerController->AddTemplateNode(
					FRigVMDispatch_Print().GetTemplateNotation(),
					FVector2D(800.0f, 0.0f), FString(), /*bSetupUndoRedo=*/ false);
				ASSERT_THAT(IsNotNull(PrintNode));
				URigVMPin* PrintValuePin = PrintNode->FindPin(TEXT("Value"));
				ASSERT_THAT(IsNotNull(PrintValuePin));
				const TRigVMTypeIndex FloatTypeIndex = FRigVMRegistry::Get().GetTypeIndex(TEXT("float"), nullptr);
				ASSERT_THAT(IsTrue(FloatTypeIndex != INDEX_NONE));
				ASSERT_THAT(IsTrue(HandlerController->ResolveWildCardPin(PrintValuePin->GetPinPath(), FloatTypeIndex, /*bSetupUndoRedo=*/ false)));

				// Exec-first link order; the third link is the one a false-positive cycle would reject.
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".ExecuteContext"),
					PrintNode->GetName() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					AddNode->GetName() + TEXT(".Result"),
					PrintNode->GetName() + TEXT(".Value"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".Payload.NotifyTotalDuration"),
					AddNode->GetName() + TEXT(".A"))));
			});
	}

	TEST_METHOD(OrderDependentCycleWarning_DataFirst_Workaround)
	{
		TestCommandBuilder
			.Do(TEXT("Same end-state as the _ExecFirst test but wired data-first; should always succeed"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;

				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));

				UAnimNextEventGraphEntry* HandlerGraphEntry = FindEventGraphEntry(Handler);
				ASSERT_THAT(IsNotNull(HandlerGraphEntry));
				URigVMGraph* HandlerEventGraph = GetGraphFromEntry(HandlerGraphEntry);
				ASSERT_THAT(IsNotNull(HandlerEventGraph));
				URigVMUnitNode* HandleNotifyNode = FindHandleNotifyEventNode(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandleNotifyNode));

				UUAFRigVMAssetEditorData* HandlerED = UE::UAF::UncookedOnly::FUtils::GetEditorData(Handler);
				URigVMController* HandlerController = CastChecked<IRigVMClientHost>(HandlerED)->GetController(HandlerEventGraph);
				ASSERT_THAT(IsNotNull(HandlerController));

				URigVMUnitNode* AddNode = HandlerController->AddUnitNode(
					FRigVMFunction_MathFloatAdd::StaticStruct(),
					TEXT("Execute"),
					FVector2D(400.0f, 0.0f),
					FString(),
					/*bSetupUndoRedo=*/ false);
				ASSERT_THAT(IsNotNull(AddNode));

				URigVMNode* PrintNode = HandlerController->AddTemplateNode(
					FRigVMDispatch_Print().GetTemplateNotation(),
					FVector2D(800.0f, 0.0f), FString(), /*bSetupUndoRedo=*/ false);
				ASSERT_THAT(IsNotNull(PrintNode));
				URigVMPin* PrintValuePin = PrintNode->FindPin(TEXT("Value"));
				ASSERT_THAT(IsNotNull(PrintValuePin));
				const TRigVMTypeIndex FloatTypeIndex = FRigVMRegistry::Get().GetTypeIndex(TEXT("float"), nullptr);
				ASSERT_THAT(IsTrue(FloatTypeIndex != INDEX_NONE));
				ASSERT_THAT(IsTrue(HandlerController->ResolveWildCardPin(PrintValuePin->GetPinPath(), FloatTypeIndex, /*bSetupUndoRedo=*/ false)));

				// Data wires first, then exec.
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".Payload.NotifyTotalDuration"),
					AddNode->GetName() + TEXT(".A"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					AddNode->GetName() + TEXT(".Result"),
					PrintNode->GetName() + TEXT(".Value"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, HandlerEventGraph,
					HandleNotifyNode->GetName() + TEXT(".ExecuteContext"),
					PrintNode->GetName() + TEXT(".ExecuteContext"))));
			});
	}

	// When 2+ same-class notifies fire in one drain, FireAll dispatches every one while HighestWeight
	// collapses the group to a single winner. Two same-class notifies at the same time → one group; the
	// handler counts fires. Crossing-count-independent: FireAll total == 2 × HighestWeight total, both > 0.
	TEST_METHOD(Filter_Grouping_FireAllVsHighestWeight)
	{
		TestCommandBuilder
			.Do(TEXT("Grouping: two same-class notifies in one drain — FireAll fires both, HighestWeight fires one"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_FilterGrouping")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<float>(), TEXT("Count"), TEXT("0.0"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				// Handler: Count += 1 on each HandleNotify.
				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SV)));
				{
					UAnimNextEventGraphEntry* EG = FindEventGraphEntry(Handler);
					URigVMGraph* Graph = GetGraphFromEntry(EG);
					ASSERT_THAT(IsNotNull(Graph));
					URigVMUnitNode* EventNode = FindHandleNotifyEventNode(Graph);
					ASSERT_THAT(IsNotNull(EventNode));

					URigVMVariableNode* GetCount = UAFTestsUtilities::AddVariableGetterNode(Handler, Graph, TEXT("Count"), TEXT("float"));
					URigVMVariableNode* SetCount = AddVariableSetterNode(Handler, Graph, TEXT("Count"), TEXT("float"));
					ASSERT_THAT(IsNotNull(GetCount));
					ASSERT_THAT(IsNotNull(SetCount));

					UUAFRigVMAssetEditorData* ED = UE::UAF::UncookedOnly::FUtils::GetEditorData(Handler);
					URigVMController* Controller = CastChecked<IRigVMClientHost>(ED)->GetController(Graph);
					URigVMUnitNode* AddNode = Controller->AddUnitNode(FRigVMFunction_MathFloatAdd::StaticStruct(), TEXT("Execute"), FVector2D(200.0, 0.0), FString(), /*bSetupUndoRedo=*/ true);
					ASSERT_THAT(IsNotNull(AddNode));
					ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(AddNode->GetName() + TEXT(".B"), TEXT("1.0"), false, true, false, false)));

					ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, Graph, EventNode->GetName() + TEXT(".ExecuteContext"), SetCount->GetName() + TEXT(".ExecuteContext"))));
					ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, Graph, GetCount->GetName() + TEXT(".Value"), AddNode->GetName() + TEXT(".A"))));
					ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, Graph, AddNode->GetName() + TEXT(".Result"), SetCount->GetName() + TEXT(".Value"))));
					UUAFRigVMAssetLibrary::RecompileVM(Handler);
				}

				// Two same-class notifies at the SAME time → same drain → same group.
				for (int32 i = 0; i < 2; ++i)
				{
					UUAFAnimNotify* Notify = NewObject<UUAFAnimNotify>(Sequence);
					SetNotifyHandler(Notify, Handler);
					AddUAFNotifyToSequence(Sequence, Notify, /*Time=*/ 0.05f);
				}

				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV)));
				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));
				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph, FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));
				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);
					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);
					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false)));
				}
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));
				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference CountRef = FAnimNextVariableReference::FromName(TEXT("Count"), SV);
				auto GetCountFloat = [&]()
				{
					float Out = -1.0f;
					SystemRef.DebugReadInternalVariable(CountRef, FAnimNextParamType::GetType<float>(),
						[&Out](TConstArrayView<uint8> InData) { if (InData.Num() >= sizeof(float)) { FMemory::Memcpy(&Out, InData.GetData(), sizeof(float)); } });
					return Out;
				};
				auto SetCountFloat = [&](float V)
				{
					SystemRef.DebugWriteInternalVariable(CountRef, FAnimNextParamType::GetType<float>(), [&V](TArrayView<uint8> InData) { FMemory::Memcpy(InData.GetData(), &V, sizeof(float)); });
				};
				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				// FireAll: every same-class notify in the drain fires.
				Handler->SetFilterMode(EUAFNotifyFilterMode::FireAll);
				SetCountFloat(0.0f);
				for (int32 Step = 0; Step < 10; ++Step) { SystemRef.RunEvent(PrePhysics, 0.1f); }
				const float FireAllCount = GetCountFloat();

				// HighestWeight: the group collapses to one winner per crossing.
				Handler->SetFilterMode(EUAFNotifyFilterMode::HighestWeight);
				SetCountFloat(0.0f);
				for (int32 Step = 0; Step < 10; ++Step) { SystemRef.RunEvent(PrePhysics, 0.1f); }
				const float HighestWeightCount = GetCountFloat();

				// FireAll fires 2 per crossing, HighestWeight 1; broken grouping would make these equal.
				ASSERT_THAT(IsTrue(HighestWeightCount >= 1.0f));
				ASSERT_THAT(IsNear(FireAllCount, 2.0f * HighestWeightCount, 1e-3f));

				SystemRef.Reset();
			});
	}

	// HighestWeight selects by REAL per-source blend weight. A static TwoWayBlend (Alpha=0.3 → weights
	// 0.7 / 0.3) of two players of the same notify-carrying sequence: both emit the notify (each stamped
	// with its child weight); HighestWeight dispatches only the 0.7 source, so the SV reads ~0.7.
	TEST_METHOD(Filter_HighestWeight_PicksHeavierBlendedSource)
	{
		TestCommandBuilder
			.Do(TEXT("HighestWeight picks the heavier blended source (TwoWayBlend Alpha=0.3 → winner weight 0.7)"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_FilterWeight")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<float>(), TEXT("ObservedWeight"), TEXT("-1.0"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				// Handler writes Payload.CurrentWeight → ObservedWeight; FilterMode HighestWeight.
				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				Handler->SetFilterMode(EUAFNotifyFilterMode::HighestWeight);
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SV)));
				{
					UAnimNextEventGraphEntry* EG = FindEventGraphEntry(Handler);
					URigVMGraph* Graph = GetGraphFromEntry(EG);
					ASSERT_THAT(IsNotNull(Graph));
					URigVMUnitNode* EventNode = FindHandleNotifyEventNode(Graph);
					ASSERT_THAT(IsNotNull(EventNode));
					URigVMVariableNode* SetObserved = AddVariableSetterNode(Handler, Graph, TEXT("ObservedWeight"), TEXT("float"));
					ASSERT_THAT(IsNotNull(SetObserved));
					ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, Graph, EventNode->GetName() + TEXT(".ExecuteContext"), SetObserved->GetName() + TEXT(".ExecuteContext"))));
					ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, Graph, EventNode->GetName() + TEXT(".Payload.CurrentWeight"), SetObserved->GetName() + TEXT(".Value"))));
					UUAFRigVMAssetLibrary::RecompileVM(Handler);
				}

				// One notify at t=0.05; both blend children sample this sequence, so both emit it (with their weight).
				UUAFAnimNotify* Notify = NewObject<UUAFAnimNotify>(Sequence);
				SetNotifyHandler(Notify, Handler);
				AddUAFNotifyToSequence(Sequence, Notify, /*Time=*/ 0.05f);

				// RunAnimNode runs a static TwoWayBlend (Alpha=0.3) of two players.
				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV)));
				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));
				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph, FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));
				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> SeqA;
					SeqA.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					{
						UE::UAF::FUAFSequencePlayerNodeDesc& D = SeqA.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
						D.Sequence = Sequence;
						D.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
					}
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> SeqB;
					SeqB.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					{
						UE::UAF::FUAFSequencePlayerNodeDesc& D = SeqB.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
						D.Sequence = Sequence;
						D.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
					}

					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BlendBase;
					BlendBase.InitializeAs<UE::UAF::FUAFTwoWayBlendDesc>();
					{
						UE::UAF::FUAFTwoWayBlendDesc& BD = BlendBase.GetMutable<UE::UAF::FUAFTwoWayBlendDesc>();
						BD.InputA.SetBase(SeqA);
						BD.InputB.SetBase(SeqB);
						BD.Alpha.SetConstantValue(0.3f); // InputA weight 0.7, InputB weight 0.3
					}

					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BlendBase);
					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);
					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false)));
				}
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));
				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference ObservedRef = FAnimNextVariableReference::FromName(TEXT("ObservedWeight"), SV);
				auto GetObserved = [&]()
				{
					float Out = -99.0f;
					SystemRef.DebugReadInternalVariable(ObservedRef, FAnimNextParamType::GetType<float>(),
						[&Out](TConstArrayView<uint8> InData) { if (InData.Num() >= sizeof(float)) { FMemory::Memcpy(&Out, InData.GetData(), sizeof(float)); } });
					return Out;
				};
				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				for (int32 Step = 0; Step < 5; ++Step) { SystemRef.RunEvent(PrePhysics, 0.1f); }

				// HighestWeight winner is InputA (weight 1-Alpha = 0.7).
				ASSERT_THAT(IsNear(GetObserved(), 0.7f, 0.05f));

				SystemRef.Reset();
			});
	}

	// During a Blend-By-Bool transition the source blends OUT at the HIGHER weight and the target IN at
	// the LOWER, so the two modes pick OPPOSITE instances: HighestWeight → source (false), MostRecentlyActive
	// → target (true). Each is seeded opposite its expected outcome, so neither a no-op nor the wrong mode passes.
	TEST_METHOD(Filter_StateNotify_HighestWeight_PicksBlendingOutSource)
	{
		TestCommandBuilder
			.Do(TEXT("HighestWeight (state): blending-OUT source has higher weight → its instance (TestFlag=false) wins"), [&]()
			{
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;
				// Seed true; HighestWeight picks the blending-out source (false).
				const FStateDiscriminatorResult R = RunStateDiscriminator(EUAFNotifyFilterMode::HighestWeight, /*Seed=*/ true);
				ASSERT_THAT(IsTrue(R.bBuilt));
				ASSERT_THAT(IsFalse(R.ObservedFlag));
			});
	}

	TEST_METHOD(Filter_StateNotify_MostRecentlyActive_PicksBlendingInTarget)
	{
		TestCommandBuilder
			.Do(TEXT("MostRecentlyActive (state): blending-IN target wins despite lower weight → its instance (TestFlag=true)"), [&]()
			{
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;
				// Seed false; MRA picks the blending-in target (true).
				const FStateDiscriminatorResult R = RunStateDiscriminator(EUAFNotifyFilterMode::MostRecentlyActive, /*Seed=*/ false);
				ASSERT_THAT(IsTrue(R.bBuilt));
				ASSERT_THAT(IsTrue(R.ObservedFlag));
			});
	}

	// 4 same-class point notifies on the SAME sequence within the debounce window all fire (the same-anim
	// exception resets the window). A naive debounce would suppress notifies 2-4 (count 1); we assert exactly 4.
	TEST_METHOD(Filter_Debounce_TapDance_SameSequenceAllFire)
	{
		TestCommandBuilder
			.Do(TEXT("DebounceHighestWeight: 4 same-class notifies on one sequence within the window all fire (same-anim exception)"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_TapDance")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<float>(), TEXT("Count"), TEXT("0.0"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				// Handler: Count += 1 per HandleNotify. DebounceHighestWeight, window 0.5s.
				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SV)));
				Handler->SetFilterMode(EUAFNotifyFilterMode::DebounceHighestWeight);
				Handler->SetDebounceTime(0.5f);
				{
					UAnimNextEventGraphEntry* EG = FindEventGraphEntry(Handler);
					URigVMGraph* Graph = GetGraphFromEntry(EG);
					ASSERT_THAT(IsNotNull(Graph));
					URigVMUnitNode* EventNode = FindHandleNotifyEventNode(Graph);
					ASSERT_THAT(IsNotNull(EventNode));
					ASSERT_THAT(IsTrue(WireEventNodeIncrementsCounter(Handler, Graph, EventNode, TEXT("Count"))));
					UUAFRigVMAssetLibrary::RecompileVM(Handler);
				}

				// 4 same-class notifies inside one 0.5s window, all on the SAME sequence.
				for (const float T : { 0.05f, 0.15f, 0.25f, 0.35f })
				{
					UUAFAnimNotify* Notify = NewObject<UUAFAnimNotify>(Sequence);
					SetNotifyHandler(Notify, Handler);
					AddUAFNotifyToSequence(Sequence, Notify, T);
				}

				// Single sequence player (no blend) so SourceAnim is identical for all four.
				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV)));
				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));
				TArray<UEdGraphPin*> FromPins;
				UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph, FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
				ASSERT_THAT(IsNotNull(RunAnimNode));
				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BaseNodeStruct;
					BaseNodeStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& Desc = BaseNodeStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					Desc.Sequence = Sequence;
					Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
					UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
					AnimNodeDescEx.SetBase(BaseNodeStruct);
					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);
					URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
					ASSERT_THAT(IsTrue(SystemController->SetPinDefaultValue(RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false)));
				}
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));
				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference CountRef = FAnimNextVariableReference::FromName(TEXT("Count"), SV);
				auto GetCount = [&]()
				{
					float Out = -1.0f;
					SystemRef.DebugReadInternalVariable(CountRef, FAnimNextParamType::GetType<float>(),
						[&Out](TConstArrayView<uint8> InData) { if (InData.Num() >= sizeof(float)) { FMemory::Memcpy(&Out, InData.GetData(), sizeof(float)); } });
					return Out;
				};
				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				// One pass to 0.5s crosses all four notify times.
				for (int32 Step = 0; Step < 5; ++Step) { SystemRef.RunEvent(PrePhysics, 0.1f); }

				// All four fire (same sequence → same-anim exception).
				ASSERT_THAT(IsNear(GetCount(), 4.0f, 1e-3f));

				SystemRef.Reset();
			});
	}

	// A same-class notify on a DIFFERENT sequence within the window is blocked. FalseSeq fires (Count→1);
	// after a toggle TrueSeq's notify crosses inside the window but on a different SourceAnim and is
	// suppressed. Non-vacuous both ends: Count reaches 1 (handler works) but not 2 (cross-seq blocked).
	TEST_METHOD(Filter_Debounce_CrossSequence_BlocksDifferentAnim)
	{
		TestCommandBuilder
			.Do(TEXT("DebounceHighestWeight: a different-sequence same-class notify within the window is blocked"), [&]()
			{
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;
				const FCrossSeqDebounceResult R = RunCrossSequenceDebounce(EUAFNotifyFilterMode::DebounceHighestWeight);
				ASSERT_THAT(IsTrue(R.bBuilt));
				ASSERT_THAT(IsNear(R.CountAfterFirst, 1.0f, 1e-3f));   // the first notify really fired.
				ASSERT_THAT(IsNear(R.CountAfterCross, 1.0f, 1e-3f));   // cross-sequence refire suppressed.
			});
	}

	// As Filter_Debounce_CrossSequence_BlocksDifferentAnim, but for DebounceMostRecentlyActive — pins
	// that the window logic is wired for the MRA-combo mode too. Same outcome: first fires, cross-seq blocked.
	TEST_METHOD(Filter_Debounce_MRA_CrossSequence_BlocksDifferentAnim)
	{
		TestCommandBuilder
			.Do(TEXT("DebounceMostRecentlyActive: a different-sequence same-class notify within the window is blocked"), [&]()
			{
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;
				const FCrossSeqDebounceResult R = RunCrossSequenceDebounce(EUAFNotifyFilterMode::DebounceMostRecentlyActive);
				ASSERT_THAT(IsTrue(R.bBuilt));
				ASSERT_THAT(IsNear(R.CountAfterFirst, 1.0f, 1e-3f));
				ASSERT_THAT(IsNear(R.CountAfterCross, 1.0f, 1e-3f));
			});
	}

	// StateSwitchBehavior::Continue: when the winning state-notify instance switches mid-blend, the
	// dispatcher must NOT churn lifecycle events. Across the blend Begin stays 1 and End stays 0 while
	// Tick advances (EndThenBegin would push Begin≥2 / End≥1).
	TEST_METHOD(Filter_StateSwitch_Continue_NoBeginEndChurn)
	{
		TestCommandBuilder
			.Do(TEXT("StateSwitchBehavior Continue: winner switch mid-blend produces no Begin/End churn (Begin==1, End==0, Tick>0)"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				UAnimSequence* FalseSeq = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				UAnimSequence* TrueSeq  = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(FalseSeq));
				ASSERT_THAT(IsNotNull(TrueSeq));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_StateSwitchContinue")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(),  TEXT("Pick"),       TEXT("False"));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<float>(), TEXT("BeginCount"), TEXT("0.0"));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<float>(), TEXT("TickCount"),  TEXT("0.0"));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<float>(), TEXT("EndCount"),   TEXT("0.0"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				// Begin/Tick/End each increment a counter. HighestWeight switches the winner at the crossover; Continue.
				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SV)));
				Handler->SetNotifyClass(UUAFNotifyPipelineParamTestNotifyState::StaticClass());
				Handler->SetFilterMode(EUAFNotifyFilterMode::HighestWeight);
				Handler->SetStateSwitchBehavior(EUAFNotifyStateSwitchBehavior::Continue);
				{
					UAnimNextEventGraphEntry* EG = FindEventGraphEntry(Handler);
					URigVMGraph* Graph = GetGraphFromEntry(EG);
					ASSERT_THAT(IsNotNull(Graph));
					URigVMUnitNode* BeginNode = FindEventNodeByStruct(Graph, FRigUnit_HandleNotifyBegin::StaticStruct());
					URigVMUnitNode* TickNode  = FindEventNodeByStruct(Graph, FRigUnit_HandleNotifyTick::StaticStruct());
					URigVMUnitNode* EndNode   = FindEventNodeByStruct(Graph, FRigUnit_HandleNotifyEnd::StaticStruct());
					ASSERT_THAT(IsTrue(WireEventNodeIncrementsCounter(Handler, Graph, BeginNode, TEXT("BeginCount"))));
					ASSERT_THAT(IsTrue(WireEventNodeIncrementsCounter(Handler, Graph, TickNode,  TEXT("TickCount"))));
					ASSERT_THAT(IsTrue(WireEventNodeIncrementsCounter(Handler, Graph, EndNode,   TEXT("EndCount"))));
					UUAFRigVMAssetLibrary::RecompileVM(Handler);
				}

				// Same-class state notify spanning the playback window on both sequences.
				PlaceParamStateNotify(FalseSeq, Handler, /*TestFlag=*/ false, /*Start=*/ 0.0f, /*Duration=*/ 0.95f);
				PlaceParamStateNotify(TrueSeq,  Handler, /*TestFlag=*/ true,  /*Start=*/ 0.0f, /*Duration=*/ 0.95f);

				UUAFSystem* System = BuildBlendByBoolSystem(SV, FalseSeq, TrueSeq, /*TransitionDuration=*/ 0.5f, TEXT("Pick"));
				ASSERT_THAT(IsNotNull(System));

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));
				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference PickRef       = FAnimNextVariableReference::FromName(TEXT("Pick"),       SV);
				const FAnimNextVariableReference BeginCountRef = FAnimNextVariableReference::FromName(TEXT("BeginCount"), SV);
				const FAnimNextVariableReference TickCountRef  = FAnimNextVariableReference::FromName(TEXT("TickCount"),  SV);
				const FAnimNextVariableReference EndCountRef   = FAnimNextVariableReference::FromName(TEXT("EndCount"),   SV);
				auto SetPick = [&](bool InValue)
				{
					uint8 Buf = InValue ? 1 : 0;
					return SystemRef.DebugWriteInternalVariable(PickRef, FAnimNextParamType::GetType<bool>(), [&Buf](TArrayView<uint8> InData) { InData[0] = Buf; }) == EPropertyBagResult::Success;
				};
				auto GetFloat = [&](const FAnimNextVariableReference& InRef)
				{
					float Out = -1.0f;
					SystemRef.DebugReadInternalVariable(InRef, FAnimNextParamType::GetType<float>(),
						[&Out](TConstArrayView<uint8> InData) { if (InData.Num() >= sizeof(float)) { FMemory::Memcpy(&Out, InData.GetData(), sizeof(float)); } });
					return Out;
				};
				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				// Settle on FalseSeq: it becomes active (Begin once) and Ticks.
				ASSERT_THAT(IsTrue(SetPick(false)));
				SystemRef.RunEvent(PrePhysics, 0.1f);
				SystemRef.RunEvent(PrePhysics, 0.1f);
				ASSERT_THAT(IsNear(GetFloat(BeginCountRef), 1.0f, 1e-3f));   // one genuine Begin so far.

				// Toggle and run the full 0.5s transition (winner switches source→target at the crossover).
				ASSERT_THAT(IsTrue(SetPick(true)));
				for (int32 Step = 0; Step < 6; ++Step) { SystemRef.RunEvent(PrePhysics, 0.1f); }

				// Continue: no churn. Begin still 1 (target's Begin suppressed as non-winner), End still 0 (source's
				// End suppressed), Tick advanced.
				ASSERT_THAT(IsNear(GetFloat(BeginCountRef), 1.0f, 1e-3f));
				ASSERT_THAT(IsNear(GetFloat(EndCountRef),   0.0f, 1e-3f));
				ASSERT_THAT(IsTrue(GetFloat(TickCountRef) >= 3.0f));

				SystemRef.Reset();
			});
	}

	// StateSwitchBehavior::EndThenBegin: the counterpart to the Continue test. The same winner-switch
	// hands off the lifecycle — End the outgoing winner, Begin the incoming one — so Begin reaches 2 and
	// End reaches 1 (where Continue held 1 / 0).
	TEST_METHOD(Filter_StateSwitch_EndThenBegin_HandsOffLifecycle)
	{
		TestCommandBuilder
			.Do(TEXT("StateSwitchBehavior EndThenBegin: winner switch mid-blend ends the old + begins the new (Begin==2, End==1, Tick>0)"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				UAnimSequence* FalseSeq = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				UAnimSequence* TrueSeq  = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 1.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(FalseSeq));
				ASSERT_THAT(IsNotNull(TrueSeq));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_StateSwitchEndThenBegin")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(),  TEXT("Pick"),       TEXT("False"));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<float>(), TEXT("BeginCount"), TEXT("0.0"));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<float>(), TEXT("TickCount"),  TEXT("0.0"));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<float>(), TEXT("EndCount"),   TEXT("0.0"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				// Begin/Tick/End each increment a counter. HighestWeight switches the winner; EndThenBegin hands off.
				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SV)));
				Handler->SetNotifyClass(UUAFNotifyPipelineParamTestNotifyState::StaticClass());
				Handler->SetFilterMode(EUAFNotifyFilterMode::HighestWeight);
				Handler->SetStateSwitchBehavior(EUAFNotifyStateSwitchBehavior::EndThenBegin);
				{
					UAnimNextEventGraphEntry* EG = FindEventGraphEntry(Handler);
					URigVMGraph* Graph = GetGraphFromEntry(EG);
					ASSERT_THAT(IsNotNull(Graph));
					URigVMUnitNode* BeginNode = FindEventNodeByStruct(Graph, FRigUnit_HandleNotifyBegin::StaticStruct());
					URigVMUnitNode* TickNode  = FindEventNodeByStruct(Graph, FRigUnit_HandleNotifyTick::StaticStruct());
					URigVMUnitNode* EndNode   = FindEventNodeByStruct(Graph, FRigUnit_HandleNotifyEnd::StaticStruct());
					ASSERT_THAT(IsTrue(WireEventNodeIncrementsCounter(Handler, Graph, BeginNode, TEXT("BeginCount"))));
					ASSERT_THAT(IsTrue(WireEventNodeIncrementsCounter(Handler, Graph, TickNode,  TEXT("TickCount"))));
					ASSERT_THAT(IsTrue(WireEventNodeIncrementsCounter(Handler, Graph, EndNode,   TEXT("EndCount"))));
					UUAFRigVMAssetLibrary::RecompileVM(Handler);
				}

				// Same-class state notify spanning the playback window on both sequences.
				PlaceParamStateNotify(FalseSeq, Handler, /*TestFlag=*/ false, /*Start=*/ 0.0f, /*Duration=*/ 0.95f);
				PlaceParamStateNotify(TrueSeq,  Handler, /*TestFlag=*/ true,  /*Start=*/ 0.0f, /*Duration=*/ 0.95f);

				UUAFSystem* System = BuildBlendByBoolSystem(SV, FalseSeq, TrueSeq, /*TransitionDuration=*/ 0.5f, TEXT("Pick"));
				ASSERT_THAT(IsNotNull(System));

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));
				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FAnimNextVariableReference PickRef       = FAnimNextVariableReference::FromName(TEXT("Pick"),       SV);
				const FAnimNextVariableReference BeginCountRef = FAnimNextVariableReference::FromName(TEXT("BeginCount"), SV);
				const FAnimNextVariableReference TickCountRef  = FAnimNextVariableReference::FromName(TEXT("TickCount"),  SV);
				const FAnimNextVariableReference EndCountRef   = FAnimNextVariableReference::FromName(TEXT("EndCount"),   SV);
				auto SetPick = [&](bool InValue)
				{
					uint8 Buf = InValue ? 1 : 0;
					return SystemRef.DebugWriteInternalVariable(PickRef, FAnimNextParamType::GetType<bool>(), [&Buf](TArrayView<uint8> InData) { InData[0] = Buf; }) == EPropertyBagResult::Success;
				};
				auto GetFloat = [&](const FAnimNextVariableReference& InRef)
				{
					float Out = -1.0f;
					SystemRef.DebugReadInternalVariable(InRef, FAnimNextParamType::GetType<float>(),
						[&Out](TConstArrayView<uint8> InData) { if (InData.Num() >= sizeof(float)) { FMemory::Memcpy(&Out, InData.GetData(), sizeof(float)); } });
					return Out;
				};
				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;

				// Settle on FalseSeq: it becomes the winner (Begin once) and Ticks.
				ASSERT_THAT(IsTrue(SetPick(false)));
				SystemRef.RunEvent(PrePhysics, 0.1f);
				SystemRef.RunEvent(PrePhysics, 0.1f);
				ASSERT_THAT(IsNear(GetFloat(BeginCountRef), 1.0f, 1e-3f));   // one genuine Begin so far.

				// Toggle and run the full 0.5s transition; the winner switch Ends the source and Begins the target.
				ASSERT_THAT(IsTrue(SetPick(true)));
				for (int32 Step = 0; Step < 6; ++Step) { SystemRef.RunEvent(PrePhysics, 0.1f); }

				// Hand-off fired: Begin reached 2 (source + target Begin) and End reached 1 (source's End).
				ASSERT_THAT(IsNear(GetFloat(BeginCountRef), 2.0f, 1e-3f));
				ASSERT_THAT(IsNear(GetFloat(EndCountRef),   1.0f, 1e-3f));
				ASSERT_THAT(IsTrue(GetFloat(TickCountRef) >= 3.0f));

				SystemRef.Reset();
			});
	}

	// Notifies dispatch INLINE at the end of each RunAnimNode Execute, not batched at end-of-tick. Three
	// chained run nodes each fire a handler that does a 3-int shift (Third<-Second, Second<-First, First<-1);
	// a mid-chain Set(First=2) sits between nodes #2 and #3. Inline gives (1,2,1); a queued impl gives (1,1,1).
	TEST_METHOD(EndToEnd_NotifiesFireInlinePerRunNode_NotQueued)
	{
		TestCommandBuilder
			.Do(TEXT("Inline-per-RunAnimNode dispatch: 3 chained run nodes + a mid-chain Set must give (1,2,1), never the queued (1,1,1)"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				// SHORT looping sequence so the notify fires every 0.1s tick.
				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
				UAnimSequence* Sequence = CreateTransientAnimSequence(Skeleton, /*Duration=*/ 0.1f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				// Three int32 accumulators.
				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_InlineDispatch")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<int32>(), TEXT("bFirstNodeWrite"),  TEXT("0"));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<int32>(), TEXT("bSecondNodeRead"), TEXT("0"));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<int32>(), TEXT("bThirdNodeRead"),  TEXT("0"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				// HandleNotify performs the ordered shift (Third<-Second, Second<-First, First<-1).
				UUAFNotifyHandler* Handler = FUAFNotifyHandlerTestFixture::CreateFactoryHandlerAsset();
				ASSERT_THAT(IsNotNull(Handler));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Handler, SV)));
				{
					UAnimNextEventGraphEntry* EG = FindEventGraphEntry(Handler);
					URigVMGraph* Graph = GetGraphFromEntry(EG);
					ASSERT_THAT(IsNotNull(Graph));
					URigVMUnitNode* EventNode = FindHandleNotifyEventNode(Graph);
					ASSERT_THAT(IsNotNull(EventNode));

					URigVMVariableNode* GetSecond = UAFTestsUtilities::AddVariableGetterNode(Handler, Graph, TEXT("bSecondNodeRead"), TEXT("int32"));
					URigVMVariableNode* GetFirst  = UAFTestsUtilities::AddVariableGetterNode(Handler, Graph, TEXT("bFirstNodeWrite"),  TEXT("int32"));
					URigVMVariableNode* SetThird  = AddVariableSetterNode(Handler, Graph, TEXT("bThirdNodeRead"),  TEXT("int32"));
					URigVMVariableNode* SetSecond = AddVariableSetterNode(Handler, Graph, TEXT("bSecondNodeRead"), TEXT("int32"));
					URigVMVariableNode* SetFirst  = AddVariableSetterNode(Handler, Graph, TEXT("bFirstNodeWrite"),  TEXT("int32"), TEXT("1"));
					ASSERT_THAT(IsNotNull(GetSecond));
					ASSERT_THAT(IsNotNull(GetFirst));
					ASSERT_THAT(IsNotNull(SetThird));
					ASSERT_THAT(IsNotNull(SetSecond));
					ASSERT_THAT(IsNotNull(SetFirst));

					// Exec order enforces the shift: Event -> SetThird -> SetSecond -> SetFirst.
					ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, Graph, EventNode->GetName() + TEXT(".ExecuteContext"), SetThird->GetName()  + TEXT(".ExecuteContext"))));
					ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, Graph, SetThird->GetName()  + TEXT(".ExecuteContext"), SetSecond->GetName() + TEXT(".ExecuteContext"))));
					ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, Graph, SetSecond->GetName() + TEXT(".ExecuteContext"), SetFirst->GetName()  + TEXT(".ExecuteContext"))));
					// Data: each getter is consumed before the set that overwrites it, so they read the OLD values.
					ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, Graph, GetSecond->GetName() + TEXT(".Value"), SetThird->GetName()  + TEXT(".Value"))));
					ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Handler, Graph, GetFirst->GetName()  + TEXT(".Value"), SetSecond->GetName() + TEXT(".Value"))));
					UUAFRigVMAssetLibrary::RecompileVM(Handler);
				}

				UUAFAnimNotify* Notify = NewObject<UUAFAnimNotify>(Sequence);
				SetNotifyHandler(Notify, Handler);
				AddUAFNotifyToSequence(Sequence, Notify, /*Time=*/ 0.05f);

				// Three RunAnimNode_v2 + a mid-chain Set(bFirstNodeWrite=2), exec-chained.
				UUAFSystem* System = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(System));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV)));

				UUAFSystem_EditorData* SystemED = CastChecked<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
				IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
				ASSERT_THAT(IsNotNull(SystemClientHost));
				URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
				UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));
				URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
				ASSERT_THAT(IsNotNull(SystemController));

				auto SetRunNodePlaysSeq = [&](UEdGraphNode* InRunNode) -> bool
				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Base;
					Base.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
					UE::UAF::FUAFSequencePlayerNodeDesc& D = Base.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
					D.Sequence = Sequence;
					D.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
					UE::UAF::FUAFAnimNodeDescEx Ex;
					Ex.SetBase(Base);
					FString DefaultValue;
					UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &Ex, nullptr, nullptr, PPF_None, nullptr);
					return SystemController->SetPinDefaultValue(InRunNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false);
				};

				auto AddRunNode = [&](const FVector2f& InPos) -> UEdGraphNode*
				{
					TArray<UEdGraphPin*> FromPins;
					UEdGraphNode* Node = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
						FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, InPos);
					return Node;
				};

				UEdGraphNode* N1 = AddRunNode(FVector2f(200.0f, 0.0f));
				UEdGraphNode* N2 = AddRunNode(FVector2f(450.0f, 0.0f));
				UEdGraphNode* N3 = AddRunNode(FVector2f(950.0f, 0.0f));
				ASSERT_THAT(IsNotNull(N1));
				ASSERT_THAT(IsNotNull(N2));
				ASSERT_THAT(IsNotNull(N3));
				ASSERT_THAT(IsTrue(SetRunNodePlaysSeq(N1)));
				ASSERT_THAT(IsTrue(SetRunNodePlaysSeq(N2)));
				ASSERT_THAT(IsTrue(SetRunNodePlaysSeq(N3)));

				// Mid-chain guard: Set bFirstNodeWrite = 2 between run nodes #2 and #3.
				URigVMVariableNode* SetFirstTo2 = AddVariableSetterNode(System, SystemRigVMGraph, TEXT("bFirstNodeWrite"), TEXT("int32"), TEXT("2"));
				ASSERT_THAT(IsNotNull(SetFirstTo2));

				// Exec chain: PrePhysics -> N1 -> N2 -> Set(First=2) -> N3.
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), N1->GetFName().ToString() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System, N1->GetFName().ToString() + TEXT(".ExecuteContext"), N2->GetFName().ToString() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System, N2->GetFName().ToString() + TEXT(".ExecuteContext"), SetFirstTo2->GetName() + TEXT(".ExecuteContext"))));
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(System, SetFirstTo2->GetName() + TEXT(".ExecuteContext"), N3->GetFName().ToString() + TEXT(".ExecuteContext"))));
				UUAFRigVMAssetLibrary::RecompileVM(System);

				UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
				ASSERT_THAT(IsNotNull(World));
				UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
				ASSERT_THAT(IsTrue(SystemRef.IsValid()));
				FStubOutputAdapter Adapter;
				Adapter.SkeletalMesh = SkeletalMesh;
				SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
				{
					InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
					{
						InOutputComp.BindSystemOutputAdapter(Adapter);
					});
				});

				const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;
				for (int32 Step = 0; Step < 5; ++Step)
				{
					SystemRef.RunEvent(PrePhysics, 0.1f);
				}

				auto GetInt = [&](FName InVarName) -> int32
				{
					int32 V = 0;
					SystemRef.DebugReadInternalVariable(FAnimNextVariableReference::FromName(InVarName, SV), FAnimNextParamType::GetType<int32>(),
						[&V](TConstArrayView<uint8> InData) { if (InData.Num() == sizeof(int32)) { FMemory::Memcpy(&V, InData.GetData(), sizeof(int32)); } });
					return V;
				};

				// Inline-per-run-node dispatch => (1,2,1); queued would give (1,1,1).
				ASSERT_THAT(AreEqual(GetInt(TEXT("bFirstNodeWrite")),  1));
				ASSERT_THAT(AreEqual(GetInt(TEXT("bSecondNodeRead")), 2));
				ASSERT_THAT(AreEqual(GetInt(TEXT("bThirdNodeRead")),  1));

				SystemRef.Reset();
			});
	}

};

TEST_CLASS(FUAFImmediateNotifyTests, "Animation.UAF.NotifyHandler.Immediate")
{
	// Everything below drives a 2s looping sequence in 0.1s ticks with a span at [0.3, 0.6]:
	//   frame k advances (k-1)*0.1 -> k*0.1; prediction for frame k+1 samples (k*0.1, 0.1).
	//   The span is first predicted during frame 3, so immediate Begin lands at frame 4's begin,
	//   Ticks follow while predicted active, and End lands around frame 7's begin.
	static constexpr float SpanStart = 0.3f;
	static constexpr float SpanDuration = 0.3f;
	static constexpr int32 NumFrames = 10;

	// Per-frame observations of one driven system.
	struct FDriveResult
	{
		bool bBuilt = false;
		TArray<bool> ObservedAtTopPerFrame;
		TArray<int32> AlivePerFrame;

		// The most test modifiers that one injection site held on any frame.
		int32 MaxModifiersPerSite = 0;

		// Whether every test modifier was in the site at child index Tag - 1 of the parent of the site, on every frame.
		bool bModifiersMatchTheirSiteIndex = true;

		// The tags of the test modifiers that an implicit site held, and that an authored site held, on any frame.
		TSet<int32> ModifierTagsInImplicitSites;
		TSet<int32> ModifierTagsInAuthoredSites;
	};

	// Records where the live test modifiers are. The site of a modifier is the first node above it that is not a modifier.
	static void RecordModifierSites(FDriveResult& Result)
	{
		TMap<const UE::UAF::FUAFAnimNode*, int32> ModifiersPerSite;
		for (const TPair<const UE::UAF::FUAFAnimNode*, int32>& LiveNode : UE::UAF::FUAFTestNotifySpawnedModifierNode::GetLiveNodes())
		{
			const UE::UAF::FUAFAnimNode* const Modifier = LiveNode.Key;
			if (Modifier == nullptr)
			{
				continue;
			}

			const UE::UAF::FUAFAnimNode* Site = Modifier->GetParent();
			while (Site != nullptr && Site->IsModifier())
			{
				Site = Site->GetParent();
			}
			Result.MaxModifiersPerSite = FMath::Max(Result.MaxModifiersPerSite, ++ModifiersPerSite.FindOrAdd(Site));

			const UE::UAF::FUAFAnimNode* SiteParent = Site != nullptr ? Site->GetParent() : nullptr;
			const int32 SiteIndex = SiteParent != nullptr
				? SiteParent->GetChildren().IndexOfByPredicate([Site](const UE::UAF::FUAFAnimNodePtr& Child) { return Child.GetReference() == Site; })
				: INDEX_NONE;
			Result.bModifiersMatchTheirSiteIndex &= SiteIndex == LiveNode.Value - 1;

			// The injection site that holds the modifier is the first site above it. An implicit site is a modifier, so the loop above passed it.
			for (const UE::UAF::FUAFAnimNode* Node = Modifier->GetParent(); Node != nullptr; Node = Node->GetParent())
			{
				if (const UE::UAF::FUAFNotifyInjectionSiteAnimNode* InjectionSite = AsInjectionSite(Node))
				{
					(InjectionSite->IsImplicit() ? Result.ModifierTagsInImplicitSites : Result.ModifierTagsInAuthoredSites).Add(LiveNode.Value);
					break;
				}
			}
		}
	}

	static TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeSequencePlayerDesc(UAnimSequence* InSequence)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
		Desc.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
		UE::UAF::FUAFSequencePlayerNodeDesc& PlayerDesc = Desc.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
		PlayerDesc.Sequence = InSequence;
		PlayerDesc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
		return Desc;
	}

	// Builds a one-run-node system playing InAnimNodeDesc, optionally with an observer copy
	// (Get "X" -> Set "ObservedAtTop") exec-chained BEFORE the run node, then drives NumFrames.
	// The observer proves begin-execution writes are visible to logic running ahead of the animation.
	static FDriveResult BuildAndDrive(UUAFSharedVariables* InSV, USkeletalMesh* InSkeletalMesh,
		const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InAnimNodeDesc, bool bInWireObserver,
		UAbstractSkeletonSetBinding* InSetBinding = nullptr, UAbstractSkeletonLabelBinding* InLabelBinding = nullptr)
	{
		using namespace UE::UAF::Tests;
		using namespace UE::UAF::Tests::NotifyHandler;
		using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

		FDriveResult Result;

		UUAFSystem* System = Cast<UUAFSystem>(
			UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
		if (System == nullptr || UAFTestsUtilities::AddSharedVariables(System, InSV) == nullptr)
		{
			return Result;
		}

		UUAFSystem_EditorData* SystemED = Cast<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		IRigVMClientHost* Host = Cast<IRigVMClientHost>(SystemED);
		if (Host == nullptr)
		{
			return Result;
		}
		URigVMGraph* RigGraph = Host->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
		UEdGraph* ParentGraph = Cast<UEdGraph>(Host->GetEditorObjectForRigVMGraph(RigGraph));
		URigVMController* Ctrl = Host->GetController(RigGraph);

		TArray<UEdGraphPin*> FromPins;
		UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(ParentGraph,
			FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(400.0f, 0.0f));
		if (RunAnimNode == nullptr || Ctrl == nullptr)
		{
			return Result;
		}

		UE::UAF::FUAFAnimNodeDescEx Ex;
		Ex.SetBase(InAnimNodeDesc);
		FString DescText;
		UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DescText, &Ex, nullptr, nullptr, PPF_None, nullptr);
		if (!Ctrl->SetPinDefaultValue(RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DescText, true, true, false, false))
		{
			return Result;
		}

		if (bInWireObserver)
		{
			// PrePhysics -> Set(ObservedAtTop = X) -> RunAnimNode.
			URigVMVariableNode* GetX = UAFTestsUtilities::AddVariableGetterNode(System, RigGraph, TEXT("X"), TEXT("bool"));
			URigVMVariableNode* SetObserved = AddVariableSetterNode(System, RigGraph, TEXT("ObservedAtTop"), TEXT("bool"));
			if (GetX == nullptr || SetObserved == nullptr)
			{
				return Result;
			}
			if (!UAFTestsUtilities::LinkPinsInGraph(System, RigGraph, GetX->GetName() + TEXT(".Value"), SetObserved->GetName() + TEXT(".Value"))
				|| !UAFTestsUtilities::AddLink(System, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), SetObserved->GetName() + TEXT(".ExecuteContext"))
				|| !UAFTestsUtilities::AddLink(System, SetObserved->GetName() + TEXT(".ExecuteContext"), RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext")))
			{
				return Result;
			}
		}
		else
		{
			if (!UAFTestsUtilities::AddLink(System, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext")))
			{
				return Result;
			}
		}
		UUAFRigVMAssetLibrary::RecompileVM(System);

		UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
		if (World == nullptr)
		{
			return Result;
		}
		UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
		if (!SystemRef.IsValid())
		{
			return Result;
		}

		FStubOutputAdapter Adapter;
		Adapter.SkeletalMesh = InSkeletalMesh;
		SystemRef.QueueTask([&Adapter, InSetBinding, InLabelBinding](const UE::UAF::FModuleTaskContext& InCtx)
		{
			InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
			{
				InOutputComp.BindSystemOutputAdapter(Adapter);
			});
			InCtx.AccessComponent<FUAFAbstractSkeletonBindingComponent>([InSetBinding, InLabelBinding](FUAFAbstractSkeletonBindingComponent& InBindingComp)
			{
				InBindingComp.SetSetBinding(InSetBinding);
				InBindingComp.SetLabelBinding(InLabelBinding);
			});
		});

		auto GetBoolVar = [&SystemRef, InSV](FName InVarName) -> bool
		{
			bool bValue = false;
			SystemRef.DebugReadInternalVariable(FAnimNextVariableReference::FromName(InVarName, InSV), FAnimNextParamType::GetType<bool>(),
				[&bValue](TConstArrayView<uint8> InData) { if (InData.Num() == sizeof(bool)) { FMemory::Memcpy(&bValue, InData.GetData(), sizeof(bool)); } });
			return bValue;
		};

		const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			SystemRef.RunEvent(PrePhysics, 0.1f);
			Result.ObservedAtTopPerFrame.Add(bInWireObserver ? GetBoolVar(TEXT("ObservedAtTop")) : false);
			Result.AlivePerFrame.Add(UE::UAF::FUAFTestNotifySpawnedModifierNode::AliveCount);
			RecordModifierSites(Result);
		}

		SystemRef.Reset();
		Result.bBuilt = true;
		return Result;
	}

	TEST_METHOD(ImmediateSetVariable_WriteAndRestoreObservableAtFrameTop)
	{
		TestCommandBuilder
			.Do(TEXT("Production Set Variable immediate notify: write at span begin / restore default at span end, observed before the run node"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = CreateTransientAnimSequence(SkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_ImmediateSetVariable")));
				ASSERT_THAT(IsNotNull(SV));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(), TEXT("X"),             TEXT("False"));
				UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<bool>(), TEXT("ObservedAtTop"), TEXT("False"));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				// Production notify: write X=true for the span; the handler restores the asset default (false) at End.
				UUAFSetVariableNotifyState* NotifyState = NewObject<UUAFSetVariableNotifyState>(Sequence);
				NotifyState->Variable = FAnimNextVariableReference::FromName(TEXT("X"), SV);
				NotifyState->Value.AddProperties({ FPropertyBagPropertyDesc(TEXT("X"), EPropertyBagPropertyType::Bool) });
				NotifyState->Value.SetValueBool(TEXT("X"), true);
				AddUAFNotifyStateToSequence(Sequence, NotifyState, SpanStart, SpanDuration);

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, MakeSequencePlayerDesc(Sequence), /*bInWireObserver=*/ true);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				// The observer runs before the run node, so any true frame proves the begin-execution write.
				int32 FirstTrue = INDEX_NONE;
				int32 LastTrue = INDEX_NONE;
				int32 TrueCount = 0;
				for (int32 Frame = 0; Frame < Result.ObservedAtTopPerFrame.Num(); ++Frame)
				{
					if (Result.ObservedAtTopPerFrame[Frame])
					{
						FirstTrue = (FirstTrue == INDEX_NONE) ? Frame : FirstTrue;
						LastTrue = Frame;
						++TrueCount;
					}
				}
				ASSERT_THAT(IsTrue(FirstTrue != INDEX_NONE));
				// 0-indexed: the span's first predicted frame publishes at frame 2 (advance 0.2->0.3), so
				// the write must be observable by frame index 3-4 and never before index 2.
				ASSERT_THAT(IsTrue(FirstTrue >= 2 && FirstTrue <= 4));
				// Contiguous true window matching the span, then the End restore holds for the tail.
				ASSERT_THAT(AreEqual(TrueCount, LastTrue - FirstTrue + 1));
				ASSERT_THAT(IsTrue(LastTrue <= 7));
				ASSERT_THAT(IsFalse(Result.ObservedAtTopPerFrame[NumFrames - 1]));
			});
	}

	TEST_METHOD(ImmediateSpanLifecycle_SingleBeginTickEnd)
	{
		TestCommandBuilder
			.Do(TEXT("Immediate span dispatches exactly one Begin and one End from the begin-execution path - no inline double dispatch"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				UUAFImmediateRecordingStateTestHandler::ResetCounters();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = CreateTransientAnimSequence(SkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_ImmediateLifecycle")));
				ASSERT_THAT(IsNotNull(SV));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UUAFImmediateTestNotifyState* NotifyState = NewObject<UUAFImmediateTestNotifyState>(Sequence);
				SetNotifyHandler(NotifyState, GetMutableDefault<UUAFImmediateRecordingStateTestHandler>());
				AddUAFNotifyStateToSequence(Sequence, NotifyState, SpanStart, SpanDuration);

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, MakeSequencePlayerDesc(Sequence), /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				// One Begin + one End; a Tick per predicted-active frame. Double dispatch (immediate plus
				// inline/end-of-frame) would inflate Begin or End beyond 1.
				ASSERT_THAT(AreEqual(UUAFImmediateRecordingStateTestHandler::BeginCount, 1));
				ASSERT_THAT(AreEqual(UUAFImmediateRecordingStateTestHandler::EndCount, 1));
				ASSERT_THAT(IsTrue(UUAFImmediateRecordingStateTestHandler::TickCount >= 2 && UUAFImmediateRecordingStateTestHandler::TickCount <= 5));
				ASSERT_THAT(IsTrue(UUAFImmediateRecordingStateTestHandler::bBeginHadVariablesOwner));
			});
	}

	TEST_METHOD(SpawnModifier_NamedSite_SpawnsUpdatesAndPrunes)
	{
		TestCommandBuilder
			.Do(TEXT("Spawn-modifier notify injects a test modifier at a named site for the span, then it is pruned and destroyed"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				UE::UAF::FUAFTestNotifySpawnedModifierNode::ResetCounters();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = CreateTransientAnimSequence(SkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_SpawnNamedSite")));
				ASSERT_THAT(IsNotNull(SV));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UUAFTestSpawnModifierNotifyState* NotifyState = NewObject<UUAFTestSpawnModifierNotifyState>(Sequence);
				NotifyState->SiteTag = GetUAFTestInjectionSiteTag();
				AddUAFNotifyStateToSequence(Sequence, NotifyState, SpanStart, SpanDuration);

				// Run node hosts a named injection site whose Base is the sequence player.
				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> SiteDesc;
				SiteDesc.InitializeAs<UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc>();
				UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc& Site = SiteDesc.GetMutable<UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc>();
				Site.SiteTag = GetUAFTestInjectionSiteTag();
				Site.Base.SetBase(MakeSequencePlayerDesc(Sequence));

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, SiteDesc, /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				// Spawned while the span was predicted active, updated + evaluated per frame, destroyed after.
				int32 MaxAlive = 0;
				for (int32 Alive : Result.AlivePerFrame)
				{
					MaxAlive = FMath::Max(MaxAlive, Alive);
				}
				ASSERT_THAT(AreEqual(MaxAlive, 1));
				ASSERT_THAT(AreEqual(UE::UAF::FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestNotifySpawnedModifierNode::UpdateCount >= 2));
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestPassthroughAnimOp::EvalCount >= 2));

				// The site keeps the desc of the modifier alive until the modifier is destroyed
				ASSERT_THAT(AreEqual(UE::UAF::FUAFTestNotifySpawnedModifierNode::DeadDescCount, 0));
			});
	}

	TEST_METHOD(SpawnModifier_CrossFade_EachSiteGetsItsOwnTreesModifier)
	{
		TestCommandBuilder
			.Do(TEXT("Two sites with one tag under a blend, each over a sequence with a spawn-modifier notify: each modifier lands in its own site"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				UE::UAF::FUAFTestNotifySpawnedModifierNode::ResetCounters();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_SpawnCrossFade")));
				ASSERT_THAT(IsNotNull(SV));
				IRigVMClientHost* SVClientHost = UE::UAF::UncookedOnly::FUtils::GetEditorData(SV);
				SVClientHost->RecompileVM();

				// Both trees author a site with the same tag, as two instances of one tree asset do in a cross-fade.
				// The modifier of the tree at child index I has the tag I + 1.
				auto MakeTree = [SkeletalMesh](int32 ModifierTag) -> UE::UAF::FUAFAnimNodeDescEx
				{
					UAnimSequence* Sequence = CreateTransientAnimSequence(SkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
					UUAFTestSpawnModifierNotifyState* NotifyState = NewObject<UUAFTestSpawnModifierNotifyState>(Sequence);
					NotifyState->SiteTag = GetUAFTestInjectionSiteTag();
					NotifyState->ModifierTag = ModifierTag;
					AddUAFNotifyStateToSequence(Sequence, NotifyState, SpanStart, SpanDuration);

					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> SiteDesc;
					SiteDesc.InitializeAs<UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc>();
					UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc& Site = SiteDesc.GetMutable<UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc>();
					Site.SiteTag = GetUAFTestInjectionSiteTag();
					Site.Base.SetBase(MakeSequencePlayerDesc(Sequence));

					UE::UAF::FUAFAnimNodeDescEx Tree;
					Tree.SetBase(SiteDesc);
					return Tree;
				};

				// A node that keeps the pose of its first child stands in for the blend of the two trees.
				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BlendDesc;
				BlendDesc.InitializeAs<UE::UAF::FUAFTestScopeNodeDesc>();
				BlendDesc.GetMutable<UE::UAF::FUAFTestScopeNodeDesc>().Children = { MakeTree(1), MakeTree(2) };

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, BlendDesc, /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				int32 MaxAlive = 0;
				for (const int32 Alive : Result.AlivePerFrame)
				{
					MaxAlive = FMath::Max(MaxAlive, Alive);
				}
				ASSERT_THAT(AreEqual(MaxAlive, 2));
				ASSERT_THAT(AreEqual(Result.MaxModifiersPerSite, 1));
				ASSERT_THAT(IsTrue(Result.bModifiersMatchTheirSiteIndex));
				ASSERT_THAT(AreEqual(UE::UAF::FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
			});
	}

	TEST_METHOD(SpawnModifier_CrossFade_SameAssetTwiceSharesOneSpan)
	{
		TestCommandBuilder
			.Do(TEXT("Two players of one sequence with an untagged spawn state, as a cross-fade within one asset: one span, one modifier, in one implicit site"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				UE::UAF::FUAFTestNotifySpawnedModifierNode::ResetCounters();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UUAFSharedVariables* SV = MakeEmptySharedVariables(TEXT("SV_SpawnSameAssetTwice"));
				ASSERT_THAT(IsNotNull(SV));

				// Known limitation, pinned here: the dispatcher keys a span by its notify event, so both players feed one span and the
				// modifier lives in the implicit site of whichever player produced the first entry. The other player gets none.
				UAnimSequence* Sequence = MakeSpawnModifierSequence(SkeletalMesh, { FGameplayTag() });
				auto MakeTree = [Sequence]() -> UE::UAF::FUAFAnimNodeDescEx
				{
					UE::UAF::FUAFAnimNodeDescEx Tree;
					Tree.SetBase(MakeSequencePlayerDesc(Sequence));
					return Tree;
				};
				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BlendDesc;
				BlendDesc.InitializeAs<UE::UAF::FUAFTestScopeNodeDesc>();
				BlendDesc.GetMutable<UE::UAF::FUAFTestScopeNodeDesc>().Children = { MakeTree(), MakeTree() };

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, BlendDesc, /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				int32 MaxAlive = 0;
				for (const int32 Alive : Result.AlivePerFrame)
				{
					MaxAlive = FMath::Max(MaxAlive, Alive);
				}
				ASSERT_THAT(AreEqual(MaxAlive, 1));
				ASSERT_THAT(AreEqual(Result.MaxModifiersPerSite, 1));
				ASSERT_THAT(IsTrue(Result.ModifierTagsInImplicitSites.Contains(1)));
				ASSERT_THAT(IsTrue(Result.ModifierTagsInAuthoredSites.IsEmpty()));
				ASSERT_THAT(AreEqual(UE::UAF::FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
			});
	}

	// -------------------------------------------------------------------------------------------
	// Implicit injection sites
	// -------------------------------------------------------------------------------------------

	// Builds a sequence carrying one spawn state per entry of InSiteTags, each spawning a modifier tagged with its index + 1.
	static UAnimSequence* MakeSpawnModifierSequence(USkeletalMesh* InSkeletalMesh, TConstArrayView<FGameplayTag> InSiteTags)
	{
		using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

		UAnimSequence* Sequence = CreateTransientAnimSequence(InSkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
		if (Sequence == nullptr)
		{
			return nullptr;
		}

		for (int32 Index = 0; Index < InSiteTags.Num(); ++Index)
		{
			UUAFTestSpawnModifierNotifyState* NotifyState = NewObject<UUAFTestSpawnModifierNotifyState>(Sequence);
			NotifyState->SiteTag = InSiteTags[Index];
			NotifyState->ModifierTag = Index + 1;
			AddUAFNotifyStateToSequence(Sequence, NotifyState, SpanStart, SpanDuration);
		}
		return Sequence;
	}

	static UUAFSharedVariables* MakeEmptySharedVariables(const TCHAR* InName)
	{
		UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
			UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
				UUAFSharedVariables::StaticClass(), InName));
		UUAFRigVMAssetLibrary::RecompileVM(SV);
		return SV;
	}

	static TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeAuthoredSiteDesc(const FGameplayTag& InSiteTag,
		const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InBase)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> SiteDesc;
		SiteDesc.InitializeAs<UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc>();
		UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc& Site = SiteDesc.GetMutable<UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc>();
		Site.SiteTag = InSiteTag;
		Site.Base.SetBase(InBase);
		return SiteDesc;
	}

	static int32 GetMaxAlive(const FDriveResult& InResult)
	{
		int32 MaxAlive = 0;
		for (int32 Alive : InResult.AlivePerFrame)
		{
			MaxAlive = FMath::Max(MaxAlive, Alive);
		}
		return MaxAlive;
	}

	TEST_METHOD(SpawnModifier_UntaggedNotify_SpawnsAtImplicitSite)
	{
		TestCommandBuilder
			.Do(TEXT("An untagged spawn-modifier notify on a bare sequence player spawns at the site created with the player, then is pruned"), [&]()
			{
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;
				using namespace UE::UAF;

				FUAFTestNotifySpawnedModifierNode::ResetCounters();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSpawnModifierSequence(SkeletalMesh, { FGameplayTag() });
				ASSERT_THAT(IsNotNull(Sequence));
				UUAFSharedVariables* SV = MakeEmptySharedVariables(TEXT("SV_SpawnImplicitSite"));
				ASSERT_THAT(IsNotNull(SV));

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, MakeSequencePlayerDesc(Sequence), /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				ASSERT_THAT(AreEqual(GetMaxAlive(Result), 1));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
				ASSERT_THAT(IsTrue(FUAFTestNotifySpawnedModifierNode::UpdateCount >= 2));
				ASSERT_THAT(IsTrue(FUAFTestPassthroughAnimOp::EvalCount >= 2));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::DeadDescCount, 0));

				// The modifier lived in the implicit site, and in no authored one.
				ASSERT_THAT(IsTrue(Result.ModifierTagsInImplicitSites.Contains(1)));
				ASSERT_THAT(IsTrue(Result.ModifierTagsInAuthoredSites.IsEmpty()));
			});
	}

	TEST_METHOD(SpawnModifier_TwoUntaggedNotifies_ShareTheImplicitSite)
	{
		TestCommandBuilder
			.Do(TEXT("Two untagged spawn states on one sequence spawn two modifiers at the same implicit site, and both despawn"), [&]()
			{
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;
				using namespace UE::UAF;

				FUAFTestNotifySpawnedModifierNode::ResetCounters();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSpawnModifierSequence(SkeletalMesh, { FGameplayTag(), FGameplayTag() });
				ASSERT_THAT(IsNotNull(Sequence));
				UUAFSharedVariables* SV = MakeEmptySharedVariables(TEXT("SV_SpawnImplicitSiteTwice"));
				ASSERT_THAT(IsNotNull(SV));

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, MakeSequencePlayerDesc(Sequence), /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				ASSERT_THAT(AreEqual(GetMaxAlive(Result), 2));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
				ASSERT_THAT(AreEqual(Result.AlivePerFrame.Last(), 0));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::DeadDescCount, 0));
				ASSERT_THAT(IsTrue(Result.ModifierTagsInImplicitSites.Contains(1)));
				ASSERT_THAT(IsTrue(Result.ModifierTagsInImplicitSites.Contains(2)));
				ASSERT_THAT(IsTrue(Result.ModifierTagsInAuthoredSites.IsEmpty()));
			});
	}

	TEST_METHOD(SpawnModifier_UntaggedNotifyUnderAuthoredSite_StaysAtImplicitSite)
	{
		TestCommandBuilder
			.Do(TEXT("A player under an authored site, tagged or not, still gets its own implicit site, and an untagged spawn goes there"), [&]()
			{
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;
				using namespace UE::UAF;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSpawnModifierSequence(SkeletalMesh, { FGameplayTag() });
				ASSERT_THAT(IsNotNull(Sequence));
				UUAFSharedVariables* SV = MakeEmptySharedVariables(TEXT("SV_SpawnImplicitUnderAuthored"));
				ASSERT_THAT(IsNotNull(SV));

				// An authored site with the test tag, then one with the empty tag, which is the tag the request names.
				const FGameplayTag AuthoredTags[] = { GetUAFTestInjectionSiteTag(), FGameplayTag() };
				for (const FGameplayTag& AuthoredTag : AuthoredTags)
				{
					FUAFTestNotifySpawnedModifierNode::ResetCounters();

					const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, MakeAuthoredSiteDesc(AuthoredTag, MakeSequencePlayerDesc(Sequence)),
						/*bInWireObserver=*/ false);
					ASSERT_THAT(IsTrue(Result.bBuilt));

					ASSERT_THAT(AreEqual(GetMaxAlive(Result), 1));
					ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
					ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::DeadDescCount, 0));
					ASSERT_THAT(IsTrue(Result.ModifierTagsInImplicitSites.Contains(1)));
					ASSERT_THAT(IsTrue(Result.ModifierTagsInAuthoredSites.IsEmpty()));
				}
			});
	}

	TEST_METHOD(SpawnModifier_TaggedAndUntaggedNotifies_EachGoToTheirSite)
	{
		TestCommandBuilder
			.Do(TEXT("Tagged and untagged spawn states on one sequence under an authored tagged site go to the authored and the implicit site"), [&]()
			{
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;
				using namespace UE::UAF;

				FUAFTestNotifySpawnedModifierNode::ResetCounters();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				// Modifier 1 is tagged, modifier 2 is not.
				UAnimSequence* Sequence = MakeSpawnModifierSequence(SkeletalMesh, { GetUAFTestInjectionSiteTag(), FGameplayTag() });
				ASSERT_THAT(IsNotNull(Sequence));
				UUAFSharedVariables* SV = MakeEmptySharedVariables(TEXT("SV_SpawnTaggedAndUntagged"));
				ASSERT_THAT(IsNotNull(SV));

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh,
					MakeAuthoredSiteDesc(GetUAFTestInjectionSiteTag(), MakeSequencePlayerDesc(Sequence)), /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				ASSERT_THAT(AreEqual(GetMaxAlive(Result), 2));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::DeadDescCount, 0));

				ASSERT_THAT(IsTrue(Result.ModifierTagsInAuthoredSites.Contains(1)));
				ASSERT_THAT(IsFalse(Result.ModifierTagsInImplicitSites.Contains(1)));
				ASSERT_THAT(IsTrue(Result.ModifierTagsInImplicitSites.Contains(2)));
				ASSERT_THAT(IsFalse(Result.ModifierTagsInAuthoredSites.Contains(2)));
			});
	}

	TEST_METHOD(SpawnModifier_UntaggedNotifyWithNoImplicitSite_IsDroppedWithEnsure)
	{
		TestCommandBuilder
			.Do(TEXT("An untagged spawn-modifier notify from a player that no implicit site encloses is dropped by the handler with an ensure"), [&]()
			{
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;
				using namespace UE::UAF;

				FUAFTestNotifySpawnedModifierNode::ResetCounters();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSpawnModifierSequence(SkeletalMesh, { FGameplayTag() });
				ASSERT_THAT(IsNotNull(Sequence));
				UUAFSharedVariables* SV = MakeEmptySharedVariables(TEXT("SV_SpawnNoImplicitSite"));
				ASSERT_THAT(IsNotNull(SV));

				// A desc that makes the player directly, so nothing wraps it.
				TInstancedStruct<FUAFAnimNodeDesc> BareDesc;
				BareDesc.InitializeAs<FUAFTestBareSequencePlayerDesc>();
				BareDesc.GetMutable<FUAFTestBareSequencePlayerDesc>().Sequence = Sequence;

				// The ensure fires once per call site and process, so its state is reset first.
				ResetEnsureStateForTest();
				FEnsureScope EnsureScope;
				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, BareDesc, /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(Result.bBuilt));
				ASSERT_THAT(IsTrue(EnsureScope.GetCount() >= 1));

				// Nothing spawned anywhere.
				ASSERT_THAT(AreEqual(GetMaxAlive(Result), 0));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
			});
	}

	// -------------------------------------------------------------------------------------------
	// Motion data requests
	// -------------------------------------------------------------------------------------------

	// Namespace the pose-attribute tests register and read results under.
	static inline const FName PoseAttributeTestNamespace = FName(TEXT("UAF::Test"));

	// Namespaced form of a test output name, matching what fulfillers publish.
	static FName ResolvedTestName(FName InName)
	{
		return FName(*FString::Printf(TEXT("%s::%s"), *PoseAttributeTestNamespace.ToString(), *InName.ToString()));
	}

	static FInstancedStruct MakeRootMotionRequest(FName InName, float InOffset,
		EUAFPoseAttributeRequestMode InMode = EUAFPoseAttributeRequestMode::GetOrAdd)
	{
		FInstancedStruct Request;
		Request.InitializeAs<FUAFRootMotionDeltaRequest>(ResolvedTestName(InName));
		FUAFRootMotionDeltaRequest& Data = Request.GetMutable<FUAFRootMotionDeltaRequest>();
		Data.SampleOffsetTime = InOffset;
		Data.Mode = InMode;
		return Request;
	}

	static FInstancedStruct MakeBoneRequest(FName InName, float InOffset, const FUAFBoneTransformLabelBinding& InBoneLabel = FUAFBoneTransformLabelBinding())
	{
		FInstancedStruct Request;
		Request.InitializeAs<FUAFBoneAttributeRequest>(ResolvedTestName(InName));
		FUAFBoneAttributeRequest& Data = Request.GetMutable<FUAFBoneAttributeRequest>();
		Data.SampleOffsetTime = InOffset;
		Data.BoneLabel = InBoneLabel;
		return Request;
	}

	static FInstancedStruct MakeCurveRequest(FName InName, FName InCurveName, float InOffset)
	{
		FInstancedStruct Request;
		Request.InitializeAs<FUAFCurveSampleRequest>(ResolvedTestName(InName));
		FUAFCurveSampleRequest& Data = Request.GetMutable<FUAFCurveSampleRequest>();
		Data.CurveName = InCurveName;
		Data.SampleOffsetTime = InOffset;
		return Request;
	}

	static TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeMotionSourceDesc(
		const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InInput,
		const FVector& InRootMotionVelocity, const FVector& InPoseTranslationPerSecond,
		float InCurveBase, float InCurveSlope, bool bInFulfill)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
		Desc.InitializeAs<UE::UAF::FUAFTestMotionSourceNodeDesc>();
		UE::UAF::FUAFTestMotionSourceNodeDesc& Source = Desc.GetMutable<UE::UAF::FUAFTestMotionSourceNodeDesc>();
		Source.Input = InInput;
		Source.RootMotionVelocity = InRootMotionVelocity;
		Source.PoseTranslationPerSecond = InPoseTranslationPerSecond;
		Source.CurveBase = InCurveBase;
		Source.CurveSlope = InCurveSlope;
		Source.bFulfillRequests = bInFulfill;
		return Desc;
	}

	static TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeRequestProbeDesc(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InInput)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
		Desc.InitializeAs<UE::UAF::FUAFTestMotionRequestProbeNodeDesc>();
		Desc.GetMutable<UE::UAF::FUAFTestMotionRequestProbeNodeDesc>().Input = InInput;
		return Desc;
	}

	static void ResetPoseAttributeTestState()
	{
		UE::UAF::FUAFTestMotionProbeAnimOp::ResetProbe();
		UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Reset();
		UE::UAF::FUAFTestMotionSourceAnimOp::FulfilledRequestCount = 0;
		UE::UAF::FUAFTestMotionSourceAnimOp::UnrequestedTransformName = NAME_None;
	}

	TEST_METHOD(PoseAttribute_Component_AddRules)
	{
		TestCommandBuilder
			.Do(TEXT("Identical GetOrAdd requests coalesce (per-holder handles); name collisions ensure and are rejected with the first request keeping the name"), [&]()
			{
				using namespace UE::UAF;

				// Collisions and zero offsets are provoked deliberately below; the component's ensures emit several error lines (condition, message, "Handled ensure", stack, blanks).
				TestRunner->AddExpectedError(TEXT("Ensure condition failed"), EAutomationExpectedErrorFlags::Contains, -1);
				TestRunner->AddExpectedError(TEXT("is already taken"), EAutomationExpectedErrorFlags::Contains, -1);
				TestRunner->AddExpectedError(TEXT("Sample the current pose instead"), EAutomationExpectedErrorFlags::Contains, -1);
				TestRunner->AddExpectedError(TEXT("Handled ensure"), EAutomationExpectedErrorFlags::Contains, -1);
				TestRunner->AddExpectedError(TEXT("Stack:"), EAutomationExpectedErrorFlags::Contains, -1);
				TestRunner->AddExpectedError(TEXT("\\[Callstack\\]"), EAutomationExpectedErrorFlags::Contains, -1);
				TestRunner->AddExpectedError(TEXT("^$"), EAutomationExpectedErrorFlags::Contains, -1);

				// The rejections below are deliberate, keep their ensures from breaking and reporting on manual runs
				const FScopedEnsureSilencer EnsureSilencer;

				FUAFPoseAttributeRequestComponent Component;

				// Requesting nodes are opaque identity keys the component never dereferences - any
				// distinct non-null pointer works for exercising the add rules.
				uint8 NodeStorage[2] = { 0, 0 };
				const FUAFAnimNode* NodeA = reinterpret_cast<const FUAFAnimNode*>(&NodeStorage[0]);
				const FUAFAnimNode* NodeB = reinterpret_cast<const FUAFAnimNode*>(&NodeStorage[1]);

				const int32 InitialRevision = Component.GetRegistrationRevision();

				const int64 SharedFirst = Component.AddRequest(NodeA, MakeRootMotionRequest(TEXT("SharedRM"), 0.5f));
				ASSERT_THAT(IsTrue(SharedFirst != INDEX_NONE));
				ASSERT_THAT(IsTrue(Component.GetRegistrationRevision() != InitialRevision));

				// Identical GetOrAdd coalesces onto the shared entry - each holder gets its own handle.
				const int64 SharedSecond = Component.AddRequest(NodeB, MakeRootMotionRequest(TEXT("SharedRM"), 0.5f));
				ASSERT_THAT(IsTrue(SharedSecond != INDEX_NONE));

				// GetOrAdd with different parameters breaks the sharing contract - fails, first kept.
				ASSERT_THAT(IsTrue(Component.AddRequest(NodeA, MakeRootMotionRequest(TEXT("SharedRM"), 0.9f)) == INDEX_NONE));

				// Add mode never reuses: a duplicate name fails even when identical.
				ASSERT_THAT(IsTrue(Component.AddRequest(NodeA, MakeRootMotionRequest(TEXT("UniqueRM"), 0.5f, EUAFPoseAttributeRequestMode::Add)) != INDEX_NONE));
				ASSERT_THAT(IsTrue(Component.AddRequest(NodeA, MakeRootMotionRequest(TEXT("UniqueRM"), 0.5f, EUAFPoseAttributeRequestMode::Add)) == INDEX_NONE));

				ASSERT_THAT(IsTrue(Component.AddRequest(NodeA, MakeBoneRequest(TEXT("SomeBone"), 0.5f)) != INDEX_NONE));

				// Zero offsets are rejected at request time and on update; valid offsets update fine.
				ASSERT_THAT(IsTrue(Component.AddRequest(NodeA, MakeRootMotionRequest(TEXT("ZeroRM"), 0.0f)) == INDEX_NONE));
				ASSERT_THAT(IsFalse(Component.UpdateRequestSampleOffset(SharedFirst, 0.0f)));
				ASSERT_THAT(IsTrue(Component.UpdateRequestSampleOffset(SharedFirst, 0.25f)));

				// A coalesced entry lives until its last holder removes it: the name stays taken
				// after the first removal, and frees only after the second.
				Component.RemoveRequest(SharedFirst);
				ASSERT_THAT(IsTrue(Component.AddRequest(NodeA, MakeRootMotionRequest(TEXT("SharedRM"), 0.9f)) == INDEX_NONE));
				Component.RemoveRequest(SharedSecond);
				ASSERT_THAT(IsTrue(Component.AddRequest(NodeA, MakeRootMotionRequest(TEXT("SharedRM"), 0.9f)) != INDEX_NONE));

				// Stale handles no-op (removing twice is safe).
				Component.RemoveRequest(SharedSecond);
			});
	}

	TEST_METHOD(PoseAttribute_SequencePlayer_FulfillsRequests)
	{
		TestCommandBuilder
			.Do(TEXT("A sequence player fulfills scoped requests: root motion + sampled pose published, unknown curve skipped"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				ResetPoseAttributeTestState();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = CreateTransientAnimSequence(SkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));
				Sequence->bEnableRootMotion = true;

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_PoseAttributeSeq")));
				ASSERT_THAT(IsNotNull(SV));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				// Bone identity goes through the abstract skeleton label system: wire the
				// skeleton's UAF user data to the test label binding (fulfillment resolves the
				// label against the evaluation context's binding).
				UAbstractSkeletonLabelCollection* LabelCollection = LoadObject<UAbstractSkeletonLabelCollection>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelCollection.SkeletalCube_LabelCollection"));
				ASSERT_THAT(IsNotNull(LabelCollection));
				UAbstractSkeletonLabelBinding* LabelBinding = LoadObject<UAbstractSkeletonLabelBinding>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelBinding.SkeletalCube_LabelBinding"));
				ASSERT_THAT(IsNotNull(LabelBinding));


				FUAFBoneTransformLabelBinding BoneBinding;
				for (const FUAFLabel& Label : LabelCollection->GetLabels())
				{
					if (Label.Label == TEXT("BoneLabel1"))
					{
						BoneBinding.LabelReference = FUAFLabelReference(LabelCollection, Label.Guid);
						break;
					}
				}
				ASSERT_THAT(IsNotNull(BoneBinding.LabelReference.LabelCollection.Get()));

				UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Add(MakeRootMotionRequest(TEXT("TestRM"), 0.5f));
				UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Add(MakeBoneRequest(TEXT("TestBone"), 0.5f, BoneBinding));
				UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Add(MakeCurveRequest(TEXT("TestCurve"), TEXT("NoSuchCurve"), 0.5f));
				UE::UAF::FUAFTestMotionProbeAnimOp::ProbeTransformName = ResolvedTestName(TEXT("TestRM"));
				UE::UAF::FUAFTestMotionProbeAnimOp::ProbeBoneName = ResolvedTestName(TEXT("TestBone"));
				UE::UAF::FUAFTestMotionProbeAnimOp::ProbeFloatName = ResolvedTestName(TEXT("TestCurve"));

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, MakeRequestProbeDesc(MakeSequencePlayerDesc(Sequence)), /*bInWireObserver=*/ false, /*InSetBinding=*/ nullptr, LabelBinding);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				// The static test sequence has no movement: presence proves the plumbing; the
				// identity value proves the extraction ran against the real asset.
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastTransformFound));
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::LastTransformValue.GetTranslation().IsNearlyZero(0.01)));
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastBoneFound));
				// The curve doesn't exist on the sequence, so the request goes unfulfilled.
				ASSERT_THAT(IsFalse(UE::UAF::FUAFTestMotionProbeAnimOp::bLastFloatFound));
			});
	}

	TEST_METHOD(PoseAttribute_BoneRequest_RelativeToCurrentRootFrame)
	{
		TestCommandBuilder
			.Do(TEXT("Bone results are anchored in the source's current root-motion frame: root travel before the request never leaks into the value"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				ResetPoseAttributeTestState();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				// Root travels from time zero, so by the last fulfillment (source time 1.0) 100 units of pre-request travel exist to leak.
				const FVector RootVelocity(100.0, 0.0, 0.0);
				UAnimSequence* Sequence = CreateTransientRootMotionAnimSequence(SkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30, RootVelocity);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_PoseAttributeBoneFrame")));
				ASSERT_THAT(IsNotNull(SV));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				// Bone identity goes through the abstract skeleton label system: wire the skeleton's UAF user data to the test label binding.
				UAbstractSkeletonLabelCollection* LabelCollection = LoadObject<UAbstractSkeletonLabelCollection>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelCollection.SkeletalCube_LabelCollection"));
				ASSERT_THAT(IsNotNull(LabelCollection));
				UAbstractSkeletonLabelBinding* LabelBinding = LoadObject<UAbstractSkeletonLabelBinding>(
					nullptr, TEXT("/UAFTestSuites/SkeletalCube_LabelBinding.SkeletalCube_LabelBinding"));
				ASSERT_THAT(IsNotNull(LabelBinding));


				FUAFBoneTransformLabelBinding BoneBinding;
				for (const FUAFLabel& Label : LabelCollection->GetLabels())
				{
					if (Label.Label == TEXT("BoneLabel1"))
					{
						BoneBinding.LabelReference = FUAFLabelReference(LabelCollection, Label.Guid);
						break;
					}
				}
				ASSERT_THAT(IsNotNull(BoneBinding.LabelReference.LabelCollection.Get()));

				UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Add(MakeRootMotionRequest(TEXT("TestRM"), 0.5f));
				UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Add(MakeBoneRequest(TEXT("TestBone"), 0.5f, BoneBinding));
				UE::UAF::FUAFTestMotionProbeAnimOp::ProbeTransformName = ResolvedTestName(TEXT("TestRM"));
				UE::UAF::FUAFTestMotionProbeAnimOp::ProbeBoneName = ResolvedTestName(TEXT("TestBone"));

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, MakeRequestProbeDesc(MakeSequencePlayerDesc(Sequence)), /*bInWireObserver=*/ false, /*InSetBinding=*/ nullptr, LabelBinding);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				// The remaining root motion over [now, now + 0.5] is 50 units regardless of 'now'.
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastTransformFound));
				ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(UE::UAF::FUAFTestMotionProbeAnimOp::LastTransformValue.GetTranslation().X, 50.0, 0.5)));

				// The bone value is its (static, ref-pose) transform composed to the locked root frame, re-anchored by the same 50-unit delta.
				// Raw anim-space sampling would instead leak the full 150 units of travel from time zero for a root-adjacent bone.
				const TOptional<FAbstractSkeleton_LabelBinding> Bound = LabelBinding->FindBinding(BoneBinding.LabelReference);
				ASSERT_THAT(IsTrue(Bound.IsSet()));
				const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetSkeleton()->GetReferenceSkeleton();
				const int32 LabeledBoneIndex = RefSkeleton.FindBoneIndex(Bound->AttributeName);
				ASSERT_THAT(IsTrue(LabeledBoneIndex != INDEX_NONE));
				FTransform ExpectedBone = RefSkeleton.GetRefBonePose()[LabeledBoneIndex];
				for (int32 ParentIndex = RefSkeleton.GetParentIndex(LabeledBoneIndex); ParentIndex != INDEX_NONE; ParentIndex = RefSkeleton.GetParentIndex(ParentIndex))
				{
					ExpectedBone = ExpectedBone * RefSkeleton.GetRefBonePose()[ParentIndex];
				}
				ExpectedBone = ExpectedBone * FTransform(RootVelocity * 0.5);

				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastBoneFound));
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::LastBoneValue.GetTranslation().Equals(ExpectedBone.GetTranslation(), 0.5)));

				ResetPoseAttributeTestState();
			});
	}

	TEST_METHOD(PoseAttribute_MLSimProducer_FulfillsAnalytic)
	{
		TestCommandBuilder
			.Do(TEXT("A synthetic (ML-sim) source fulfills requests with exact closed-form values through an intermediate modifier"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				ResetPoseAttributeTestState();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = CreateTransientAnimSequence(SkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_PoseAttributeMLSim")));
				ASSERT_THAT(IsNotNull(SV));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Add(MakeRootMotionRequest(TEXT("TestRM"), 0.5f));
				UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Add(MakeBoneRequest(TEXT("TestBone"), 0.5f));
				UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Add(MakeCurveRequest(TEXT("TestCurve"), NAME_None, 0.5f));
				UE::UAF::FUAFTestMotionProbeAnimOp::ProbeTransformName = ResolvedTestName(TEXT("TestRM"));
				UE::UAF::FUAFTestMotionProbeAnimOp::ProbeBoneName = ResolvedTestName(TEXT("TestBone"));
				UE::UAF::FUAFTestMotionProbeAnimOp::ProbeFloatName = ResolvedTestName(TEXT("TestCurve"));

				const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Chain = MakeRequestProbeDesc(
					MakeMotionSourceDesc(MakeSequencePlayerDesc(Sequence),
						/*RootMotionVelocity=*/ FVector(100.0, 0.0, 0.0),
						/*PoseTranslationPerSecond=*/ FVector(0.0, 50.0, 0.0),
						/*CurveBase=*/ 5.0f, /*CurveSlope=*/ 2.0f, /*bFulfill=*/ true));

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, Chain, /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				// Root motion over the 0.5s offset at 100 u/s along X = 50 units.
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastTransformFound));
				ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(UE::UAF::FUAFTestMotionProbeAnimOp::LastTransformValue.GetTranslation().X, 50.0, 0.1)));

				// Bone sampled at (source time 1.0 after 10 x 0.1s frames) + 0.5 = 1.5s -> Y = 75.
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastBoneFound));
				ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(UE::UAF::FUAFTestMotionProbeAnimOp::LastBoneValue.GetTranslation().Y, 75.0, 0.1)));

				// Curve at 1.5s -> 5 + 2 * 1.5 = 8.
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastFloatFound));
				ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(UE::UAF::FUAFTestMotionProbeAnimOp::LastFloatValue, 8.0f, 0.01f)));
			});
	}

	TEST_METHOD(PoseAttribute_Mirror_ReflectsRequestResultsOnly)
	{
		TestCommandBuilder
			.Do(TEXT("A mirror between a requester and its source reflects the results of the requests with the pose, and no other unbound transform"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				ResetPoseAttributeTestState();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = CreateTransientAnimSequence(SkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_PoseAttributeMirror")));
				ASSERT_THAT(IsNotNull(SV));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				// A mirror table for the cube: every bone mirrors onto itself across X
				UMirrorDataTable* MirrorDataTable = NewObject<UMirrorDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
				MirrorDataTable->RowStruct = FMirrorTableRow::StaticStruct();
				MirrorDataTable->Skeleton = SkeletalMesh->GetSkeleton();
				MirrorDataTable->MirrorAxis = EAxis::X;
				const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetSkeleton()->GetReferenceSkeleton();
				for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
				{
					FMirrorTableRow Row;
					Row.Name = RefSkeleton.GetBoneName(BoneIndex);
					Row.MirroredName = RefSkeleton.GetBoneName(BoneIndex);
					Row.MirrorEntryType = EMirrorRowType::Bone;
					MirrorDataTable->AddRow(RefSkeleton.GetBoneName(BoneIndex), Row);
				}
				MirrorDataTable->PostEditChange();

				// The requester asks for a root motion sample. The source answers it, and also publishes a transform that
				// nobody requested, which stands for anything else kept in the same map.
				const FName UnrequestedName = ResolvedTestName(TEXT("Unrequested"));
				const FTransform Unrequested(FVector(12.0, 34.0, 56.0));
				auto DriveMirror = [&](bool bMirrorBones, bool bMirrorAttributes)
				{
					ResetPoseAttributeTestState();
					UE::UAF::FUAFTestMotionSourceAnimOp::UnrequestedTransformName = UnrequestedName;
					UE::UAF::FUAFTestMotionSourceAnimOp::UnrequestedTransform = Unrequested;
					UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Add(MakeRootMotionRequest(TEXT("TestRM"), 0.5f));
					UE::UAF::FUAFTestMotionProbeAnimOp::ProbeTransformName = ResolvedTestName(TEXT("TestRM"));
					UE::UAF::FUAFTestMotionProbeAnimOp::ProbeBoneName = UnrequestedName;

					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MirrorDesc;
					UE::UAF::FUAFMirrorNodeDesc& Mirror = MirrorDesc.InitializeAs<UE::UAF::FUAFMirrorNodeDesc>();
					Mirror.MirrorDataTable = MirrorDataTable;
					Mirror.bShouldMirrorBones = bMirrorBones;
					Mirror.bShouldMirrorAttributes = bMirrorAttributes;
					Mirror.Input = MakeMotionSourceDesc(MakeSequencePlayerDesc(Sequence),
						/*RootMotionVelocity=*/ FVector(100.0, 20.0, 0.0),
						/*PoseTranslationPerSecond=*/ FVector::ZeroVector,
						/*CurveBase=*/ 0.0f, /*CurveSlope=*/ 0.0f, /*bFulfill=*/ true);

					return BuildAndDrive(SV, SkeletalMesh, MakeRequestProbeDesc(MirrorDesc), /*bInWireObserver=*/ false).bBuilt;
				};

				ASSERT_THAT(IsTrue(DriveMirror(/*bMirrorBones=*/ true, /*bMirrorAttributes=*/ true)));

				// The root motion of the frame is mirrored, as it was before: 100 u/s over a 0.1 s frame, flipped across X.
				ASSERT_THAT(IsFalse(UE::UAF::FUAFTestMotionProbeAnimOp::RootMotionPerEval.IsEmpty()));
				ASSERT_THAT(IsNear(-10.0, UE::UAF::FUAFTestMotionProbeAnimOp::RootMotionPerEval.Last().GetTranslation().X, 0.01));

				// The sample of the request is mirrored with it: 0.5 s at (100, 20) u/s, flipped across X.
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastTransformFound));
				ASSERT_THAT(IsNear(-50.0, UE::UAF::FUAFTestMotionProbeAnimOp::LastTransformValue.GetTranslation().X, 0.01));
				ASSERT_THAT(IsNear(10.0, UE::UAF::FUAFTestMotionProbeAnimOp::LastTransformValue.GetTranslation().Y, 0.01));

				// The transform nobody requested comes through as it was.
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastBoneFound));
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::LastBoneValue.Equals(Unrequested, 0.01)));

				// The results of the requests follow the attributes, like the root motion of the frame. Bones off changes neither.
				ASSERT_THAT(IsTrue(DriveMirror(/*bMirrorBones=*/ false, /*bMirrorAttributes=*/ true)));
				ASSERT_THAT(IsNear(-10.0, UE::UAF::FUAFTestMotionProbeAnimOp::RootMotionPerEval.Last().GetTranslation().X, 0.01));
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastTransformFound));
				ASSERT_THAT(IsNear(-50.0, UE::UAF::FUAFTestMotionProbeAnimOp::LastTransformValue.GetTranslation().X, 0.01));

				// Attributes off leaves both as they were.
				ASSERT_THAT(IsTrue(DriveMirror(/*bMirrorBones=*/ true, /*bMirrorAttributes=*/ false)));
				ASSERT_THAT(IsNear(10.0, UE::UAF::FUAFTestMotionProbeAnimOp::RootMotionPerEval.Last().GetTranslation().X, 0.01));
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastTransformFound));
				ASSERT_THAT(IsNear(50.0, UE::UAF::FUAFTestMotionProbeAnimOp::LastTransformValue.GetTranslation().X, 0.01));
			});
	}

	TEST_METHOD(PoseAttribute_Blend50_BlendsAndCarriesResults)
	{
		TestCommandBuilder
			.Do(TEXT("Request results blend through a two-way blend when both sides fulfill, and carry through unchanged when only one does"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = CreateTransientAnimSequence(SkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_PoseAttributeBlend")));
				ASSERT_THAT(IsNotNull(SV));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				auto MakeBlendChain = [&](bool bInSideBFulfills) -> TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>
				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> BlendDesc;
					BlendDesc.InitializeAs<UE::UAF::FUAFTwoWayBlendDesc>();
					UE::UAF::FUAFTwoWayBlendDesc& Blend = BlendDesc.GetMutable<UE::UAF::FUAFTwoWayBlendDesc>();
					Blend.InputA.SetBase(MakeMotionSourceDesc(MakeSequencePlayerDesc(Sequence),
						FVector(100.0, 0.0, 0.0), FVector(0.0, 40.0, 0.0), 0.0f, 0.0f, /*bFulfill=*/ true));
					Blend.InputB.SetBase(MakeMotionSourceDesc(MakeSequencePlayerDesc(Sequence),
						FVector(200.0, 0.0, 0.0), FVector(0.0, 80.0, 0.0), 0.0f, 0.0f, /*bFulfill=*/ bInSideBFulfills));
					Blend.Alpha.SetConstantValue(0.5f);
					Blend.bSyncPhase = false;
					return MakeRequestProbeDesc(BlendDesc);
				};

				auto ConfigureRequests = []()
				{
					UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Add(MakeRootMotionRequest(TEXT("TestRM"), 0.5f));
					UE::UAF::FUAFTestMotionRequestProbeNode::RequestsToPost.Add(MakeBoneRequest(TEXT("TestBone"), 0.5f));
					UE::UAF::FUAFTestMotionProbeAnimOp::ProbeTransformName = ResolvedTestName(TEXT("TestRM"));
					UE::UAF::FUAFTestMotionProbeAnimOp::ProbeBoneName = ResolvedTestName(TEXT("TestBone"));
				};

				// Both fulfill: results blend at the two-way blend's 50% through the registered
				// transform / bone-transform transformers.
				ResetPoseAttributeTestState();
				ConfigureRequests();
				const FDriveResult BothResult = BuildAndDrive(SV, SkeletalMesh, MakeBlendChain(/*bInSideBFulfills=*/ true), /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(BothResult.bBuilt));
				// RM over 0.5s: A = 50, B = 100 -> blended 75. Bone at 1.5s: A = 60, B = 120 -> blended 90.
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastTransformFound));
				ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(UE::UAF::FUAFTestMotionProbeAnimOp::LastTransformValue.GetTranslation().X, 75.0, 0.1)));
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastBoneFound));
				ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(UE::UAF::FUAFTestMotionProbeAnimOp::LastBoneValue.GetTranslation().Y, 90.0, 0.1)));

				// Only A fulfills: A's results carry through the blend unchanged (map-level carry).
				ResetPoseAttributeTestState();
				ConfigureRequests();
				const FDriveResult CarryResult = BuildAndDrive(SV, SkeletalMesh, MakeBlendChain(/*bInSideBFulfills=*/ false), /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(CarryResult.bBuilt));
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastTransformFound));
				ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(UE::UAF::FUAFTestMotionProbeAnimOp::LastTransformValue.GetTranslation().X, 50.0, 0.1)));
				ASSERT_THAT(IsTrue(UE::UAF::FUAFTestMotionProbeAnimOp::bLastBoneFound));
				ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(UE::UAF::FUAFTestMotionProbeAnimOp::LastBoneValue.GetTranslation().Y, 60.0, 0.1)));

				ResetPoseAttributeTestState();
			});
	}

	TEST_METHOD(PoseAttribute_AlignWarp_NoBoneWarpsRootMotion)
	{
		TestCommandBuilder
			.Do(TEXT("The align node warps root motion from a request-fulfilled remaining delta (no align bone), then releases it after the window"), [&]()
			{
				using namespace UE::UAF::Tests;
				using namespace UE::UAF::Tests::NotifyHandler;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				ResetPoseAttributeTestState();

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = CreateTransientAnimSequence(SkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				UUAFSharedVariables* SV = CastChecked<UUAFSharedVariables>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()),
						UUAFSharedVariables::StaticClass(), TEXT("SV_PoseAttributeAlign")));
				ASSERT_THAT(IsNotNull(SV));
				UUAFRigVMAssetLibrary::RecompileVM(SV);

				UClass* AlignNotifyClass = StaticLoadClass(UUAFSpawnModifierNotifyState::StaticClass(), nullptr,
					TEXT("/Script/UAFWarping.UAFAlignWarpNotifyState"));
				ASSERT_THAT(IsNotNull(AlignNotifyClass));

				// No align bone label authored: the op walks back from the authored (identity)
				// transform by the request-fulfilled remaining root motion.
				UUAFSpawnModifierNotifyState* NotifyState = NewObject<UUAFSpawnModifierNotifyState>(Sequence, AlignNotifyClass);
				NotifyState->SiteTag = GetUAFTestInjectionSiteTag();
				AddUAFNotifyStateToSequence(Sequence, NotifyState, SpanStart, SpanDuration);

				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> SiteDesc;
				SiteDesc.InitializeAs<UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc>();
				UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc& Site = SiteDesc.GetMutable<UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc>();
				Site.SiteTag = GetUAFTestInjectionSiteTag();
				Site.Base.SetBase(MakeMotionSourceDesc(MakeSequencePlayerDesc(Sequence),
					/*RootMotionVelocity=*/ FVector(100.0, 0.0, 0.0), FVector::ZeroVector, 0.0f, 0.0f, /*bFulfill=*/ true));

				const FDriveResult Result = BuildAndDrive(SV, SkeletalMesh, MakeRequestProbeDesc(SiteDesc), /*bInWireObserver=*/ false);
				ASSERT_THAT(IsTrue(Result.bBuilt));

				const TArray<FTransform>& RootMotionPerEval = UE::UAF::FUAFTestMotionProbeAnimOp::RootMotionPerEval;
				ASSERT_THAT(AreEqual(RootMotionPerEval.Num(), NumFrames));

				// Outside the window the ML-sim delta passes through untouched (+10/frame at 100 u/s).
				ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(RootMotionPerEval[0].GetTranslation().X, 10.0, 0.1)));
				ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(RootMotionPerEval[NumFrames - 1].GetTranslation().X, 10.0, 0.1)));

				// Inside the window the warp walks back toward the (identity) align target, so the
				// published root motion flips negative for at least one frame.
				int32 WarpedFrames = 0;
				for (const FTransform& RootMotion : RootMotionPerEval)
				{
					if (RootMotion.GetTranslation().X < -0.1)
					{
						++WarpedFrames;
					}
				}
				ASSERT_THAT(IsTrue(WarpedFrames >= 1 && WarpedFrames <= 5));

				ResetPoseAttributeTestState();
			});
	}

};

namespace UE::UAF::Tests::NotifyHandler
{
	// An anim graph in a module instance that holds the notify dispatcher, which injection sites read their requests from.
	// Anim nodes must be created, updated and destroyed inside a live update context, so each step opens one.
	struct FAnimGraphFixture
	{
		TStrongObjectPtr<UUAFSystem> System;
		TSharedPtr<FAnimNextModuleInstance> ModuleInstance;
		FUAFAnimNodeReferenceCollector GCReferences;

		// Nodes can keep references into their desc, so the fixture keeps a copy for as long as the graph lives.
		FUAFAnimNodeDescEx RootDesc;
		FUAFAnimNodePtr Root;

		FAnimGraphFixture()
		{
			// Nodes only read module components, so the module never initializes.
			System.Reset(NewObject<UUAFSystem>(GetTransientPackage()));
			ModuleInstance = MakeShared<FAnimNextModuleInstance>(System.Get(), nullptr, EAnimNextModuleInitMethod::None);
		}

		~FAnimGraphFixture()
		{
			// Releasing the last reference outside a live update context asserts.
			Destroy();
		}

		// Makes the graph from a desc that the caller keeps alive for as long as the graph lives.
		void CreateFromDesc(const FUAFAnimNodeDesc& InRootDesc)
		{
			FUAFAnimGraphUpdateContext Context(nullptr, ModuleInstance.Get(), GCReferences, 0.0f);
			Root = InRootDesc.CreateInstance(Context);
		}

		void Create(const FUAFAnimNodeDescEx& InRootDesc)
		{
			RootDesc = InRootDesc;
			CreateFromDesc(RootDesc.Get().Get());
		}

		void Destroy()
		{
			if (Root.IsValid())
			{
				FUAFAnimGraphUpdateContext Context(nullptr, ModuleInstance.Get(), GCReferences, 0.0f);
				Root = nullptr;
			}
		}

		TArray<FUAFAnimOp*> Update(float DeltaTime = 0.0f)
		{
			FUAFAnimGraphUpdateContext Context(nullptr, ModuleInstance.Get(), GCReferences, DeltaTime);
			return UpdateGraph(Context, *Root);
		}

		FUAFNotifyDispatcherComponent& GetDispatcher() const
		{
			return ModuleInstance->GetOrAddComponent<FUAFNotifyDispatcherComponent>();
		}

		// Follows the child at each index in turn, from the root.
		const FUAFAnimNode* GetNode(TConstArrayView<int32> ChildIndices) const
		{
			const FUAFAnimNode* Node = Root.GetReference();
			for (const int32 ChildIndex : ChildIndices)
			{
				Node = Node->GetChildAt(ChildIndex).GetReference();
			}
			return Node;
		}

		// The address that notifies and requests carry for the site at the end of ChildIndices.
		const void* GetSite(TConstArrayView<int32> ChildIndices = {}) const
		{
			return static_cast<const FUAFNotifyInjectionSiteAnimNode*>(GetNode(ChildIndices));
		}
	};
}

TEST_CLASS(FUAFNotifyInjectionSiteTests, "Animation.UAF.NotifyHandler.InjectionSite")
{
	// The injected modifiers below the site, from the top down.
	// Well formed when the chain is a container over each injected modifier, down to the base.
	struct FChain
	{
		TArray<int32> Tags;
		bool bWellFormed = true;
	};

	// An update that a test expects to fail an ensure in the site.
	struct FEnsuringUpdate
	{
		TArray<UE::UAF::FUAFAnimOp*> AnimOps;
		int32 NumEnsures = 0;
	};

	// A site over a base.
	struct FSiteFixture : UE::UAF::Tests::NotifyHandler::FAnimGraphFixture
	{
		UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc SiteDesc;

		// The node that the base desc made, or nullptr. Raw, so that it holds no reference past teardown.
		const UE::UAF::FUAFAnimNode* BaseNode = nullptr;

		int32 NextSpanId = 1;

		explicit FSiteFixture(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& BaseDesc = TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>::Make<UE::UAF::FUAFTestInjectionSiteBaseDesc>())
		{
			// The site and the requests both use the test tag, so every request is for this site. With no tag, a site takes no request.
			SiteDesc.SiteTag = GetUAFTestInjectionSiteTag();
			SiteDesc.Base.Build(BaseDesc, {});

			CreateFromDesc(SiteDesc);
			BaseNode = Root->GetNumChildren() > 0 ? Root->GetChildAt(0).GetReference() : nullptr;
		}

		~FSiteFixture()
		{
			// The desc of the site is a member here, so the site goes first.
			Destroy();
		}

		// Queues a spawn as a notify begin does, and returns the id of its span.
		int32 Spawn(FInstancedStruct&& NodeDesc, const void* TargetInjectionSite = nullptr, const FGameplayTag& SiteTag = GetUAFTestInjectionSiteTag())
		{
			FUAFNotifyModifierSpawnRequest Request;
			Request.NodeDesc = MoveTemp(NodeDesc);
			Request.TargetInjectionSite = TargetInjectionSite;
			Request.SiteTag = SiteTag;
			Request.SpanIdentity.SetNotifyInstanceID(NextSpanId);
			GetDispatcher().GetPendingModifierSpawns().Add(MoveTemp(Request));
			return NextSpanId++;
		}

		// Queues a despawn as a notify end does.
		void Despawn(int32 SpanId)
		{
			GetDispatcher().GetPendingModifierDespawns().AddUnique(SpanId);
		}

		// Runs an update and counts the ensures that fail in it, without reporting them.
		// An ensure fires once per call site and process, so the state is reset first.
		FEnsuringUpdate UpdateExpectingEnsure()
		{
			FEnsuringUpdate Result;
			ResetEnsureStateForTest();
			FEnsureScope EnsureScope;
			Result.AnimOps = GetSubGraphAnimOps(Update());
			Result.NumEnsures = EnsureScope.GetCount();
			return Result;
		}

		// The AnimOps between the push and the pop of the site.
		// A site with no base has no push and pop, so all of them. An empty list when a site with a base does not bracket them.
		TArray<UE::UAF::FUAFAnimOp*> GetSubGraphAnimOps(const TArray<UE::UAF::FUAFAnimOp*>& AnimOps) const
		{
			const UE::UAF::FUAFAnimOp* PushAnimOp = Root->GetPreAnimOp();
			if (PushAnimOp == nullptr)
			{
				return AnimOps;
			}
			if (AnimOps.Num() >= 2 && AnimOps[0] == PushAnimOp && AnimOps.Last() == Root->GetPostAnimOp())
			{
				return TArray<UE::UAF::FUAFAnimOp*>(AnimOps.GetData() + 1, AnimOps.Num() - 2);
			}
			return {};
		}

		// The AnimOp of the base, which an update queues first after the push of the site.
		const UE::UAF::FUAFAnimOp* GetBaseAnimOp() const
		{
			return BaseNode != nullptr ? BaseNode->GetPostAnimOp() : nullptr;
		}

		FChain GetChain() const
		{
			using namespace UE::UAF;

			const TMap<const FUAFAnimNode*, int32>& LiveNodes = FUAFTestNotifySpawnedModifierNode::GetLiveNodes();

			FChain Chain;
			const FUAFAnimNode* Node = Root->GetNumChildren() > 0 ? Root->GetChildAt(0).GetReference() : nullptr;
			while (Node != BaseNode)
			{
				// A container is a modifier, and is not a test modifier itself. Its only child is the injected modifier.
				const bool bIsContainer = Node != nullptr && Node->IsModifier() && Node->GetNumChildren() == 1 && !LiveNodes.Contains(Node);
				const FUAFAnimNode* Modifier = bIsContainer ? Node->GetChildAt(0).GetReference() : nullptr;
				const int32* Tag = Modifier != nullptr ? LiveNodes.Find(Modifier) : nullptr;
				if (Modifier == nullptr || Tag == nullptr)
				{
					Chain.bWellFormed = false;
					break;
				}

				Chain.Tags.Add(*Tag);
				Node = Modifier->GetChildAt(0).GetReference();
			}
			return Chain;
		}
	};

	// A desc for the test modifier that opts into notify injection.
	static FInstancedStruct MakeInjectedDesc(int32 Tag)
	{
		FInstancedStruct Desc;
		Desc.InitializeAs<UE::UAF::FUAFTestNotifySpawnedInjectedModifierDesc>();
		Desc.GetMutable<UE::UAF::FUAFTestNotifySpawnedInjectedModifierDesc>().Desc.Tag = Tag;
		return Desc;
	}

	BEFORE_EACH()
	{
		UE::UAF::FUAFTestNotifySpawnedModifierNode::ResetCounters();
		UE::UAF::FUAFTestInjectionSiteHolderNode::NumAlive = 0;
	}

	TEST_METHOD(Spawn_PutsTheModifierBetweenTheSiteAndTheBase)
	{
		TestCommandBuilder
			.Do(TEXT("An opted-in modifier takes the base as its child, under the container that keeps its desc"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;
				Fixture.Spawn(MakeInjectedDesc(1));

				const TArray<FUAFAnimOp*> AllAnimOps = Fixture.Update();
				const TArray<FUAFAnimOp*> AnimOps = Fixture.GetSubGraphAnimOps(AllAnimOps);

				const FChain Chain = Fixture.GetChain();
				ASSERT_THAT(IsTrue(Chain.bWellFormed));
				ASSERT_THAT(AreEqual(Chain.Tags.Num(), 1));
				ASSERT_THAT(AreEqual(Chain.Tags[0], 1));

				// The push and the pop of the site bracket the AnimOps of the chain.
				ASSERT_THAT(AreEqual(AllAnimOps.Num(), AnimOps.Num() + 2));

				// The base pushes its pose, then the modifier consumes it.
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::GetLiveNodes().Num(), 1));
				const FUAFAnimNode* Modifier = FUAFTestNotifySpawnedModifierNode::GetLiveNodes().CreateConstIterator()->Key;
				ASSERT_THAT(AreEqual(AnimOps.Num(), 2));
				ASSERT_THAT(IsTrue(AnimOps[0] == Fixture.GetBaseAnimOp()));
				ASSERT_THAT(IsTrue(AnimOps[1] == Modifier->GetPostAnimOp()));

				// The request is consumed.
				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierSpawns().IsEmpty()));
			});
	}

	TEST_METHOD(Spawn_StacksWithTheNewestOnTop)
	{
		TestCommandBuilder
			.Do(TEXT("A later spawn goes above the earlier ones"), [&]()
			{
				FSiteFixture Fixture;
				Fixture.Spawn(MakeInjectedDesc(1));
				Fixture.Update();
				Fixture.Spawn(MakeInjectedDesc(2));
				Fixture.Update();

				const FChain Chain = Fixture.GetChain();
				ASSERT_THAT(IsTrue(Chain.bWellFormed));
				ASSERT_THAT(AreEqual(Chain.Tags.Num(), 2));
				ASSERT_THAT(AreEqual(Chain.Tags[0], 2));
				ASSERT_THAT(AreEqual(Chain.Tags[1], 1));
			});
	}

	TEST_METHOD(Despawn_RemovesOnlyThatModifier)
	{
		TestCommandBuilder
			.Do(TEXT("A despawn from the middle, the top and the bottom of the chain leaves the rest in place"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;
				const int32 FirstSpan = Fixture.Spawn(MakeInjectedDesc(1));
				Fixture.Update();
				const int32 SecondSpan = Fixture.Spawn(MakeInjectedDesc(2));
				Fixture.Update();
				const int32 ThirdSpan = Fixture.Spawn(MakeInjectedDesc(3));
				Fixture.Update();

				// From the middle of the chain, the modifier above takes the one below as its child.
				Fixture.Despawn(SecondSpan);
				Fixture.Update();
				{
					const FChain Chain = Fixture.GetChain();
					ASSERT_THAT(IsTrue(Chain.bWellFormed));
					ASSERT_THAT(AreEqual(Chain.Tags.Num(), 2));
					ASSERT_THAT(AreEqual(Chain.Tags[0], 3));
					ASSERT_THAT(AreEqual(Chain.Tags[1], 1));
				}

				// From the top of the chain, the site takes the one below as its child.
				Fixture.Despawn(ThirdSpan);
				Fixture.Update();
				{
					const FChain Chain = Fixture.GetChain();
					ASSERT_THAT(IsTrue(Chain.bWellFormed));
					ASSERT_THAT(AreEqual(Chain.Tags.Num(), 1));
					ASSERT_THAT(AreEqual(Chain.Tags[0], 1));
				}

				// The last one leaves the site over its base again.
				Fixture.Despawn(FirstSpan);
				const TArray<FUAFAnimOp*> AnimOps = Fixture.GetSubGraphAnimOps(Fixture.Update());
				const FChain Chain = Fixture.GetChain();
				ASSERT_THAT(IsTrue(Chain.bWellFormed));
				ASSERT_THAT(IsTrue(Chain.Tags.IsEmpty()));
				ASSERT_THAT(AreEqual(AnimOps.Num(), 1));
				ASSERT_THAT(IsTrue(AnimOps[0] == Fixture.GetBaseAnimOp()));

				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierDespawns().IsEmpty()));
			});
	}

	TEST_METHOD(Despawn_ModifierReadsItsDescUntilDestroyed)
	{
		TestCommandBuilder
			.Do(TEXT("The desc outlives a despawned modifier, which the update context destroys later"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;
				const int32 Span = Fixture.Spawn(MakeInjectedDesc(1));
				Fixture.Update();

				// The site lets go of the node during the update, and the update context destroys it as it ends.
				Fixture.Despawn(Span);
				Fixture.Update();

				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::DeadDescCount, 0));
			});
	}

	TEST_METHOD(Destroy_KeepsDescsAndDropsQueuedDespawns)
	{
		TestCommandBuilder
			.Do(TEXT("A site that dies with live modifiers keeps their descs to the end and removes their queued despawns"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;
				const int32 Span = Fixture.Spawn(MakeInjectedDesc(1));
				Fixture.Update();

				// The span ends, but the site dies before it processes the despawn.
				Fixture.Despawn(Span);
				Fixture.Destroy();

				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::DeadDescCount, 0));
				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierDespawns().IsEmpty()));
			});
	}

	TEST_METHOD(Refuse_DescThatDidNotOptIn)
	{
		TestCommandBuilder
			.Do(TEXT("A plain modifier desc, here a modifier tree, is refused and the site keeps its base"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;

				FInstancedStruct Desc;
				Desc.InitializeAs<FUAFTestNotifySpawnedModifierNodeDesc>();
				FUAFTestNotifySpawnedModifierNodeDesc Inner;
				Inner.Tag = 2;
				Desc.GetMutable<FUAFTestNotifySpawnedModifierNodeDesc>().Tag = 1;
				Desc.GetMutable<FUAFTestNotifySpawnedModifierNodeDesc>().Input = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestNotifySpawnedModifierNodeDesc>(Inner);
				Fixture.Spawn(MoveTemp(Desc));

				const FEnsuringUpdate EnsuringUpdate = Fixture.UpdateExpectingEnsure();
				ASSERT_THAT(IsTrue(EnsuringUpdate.NumEnsures > 0));

				// Nothing is spawned, the site still passes its base through, and the request is consumed.
				const FChain Chain = Fixture.GetChain();
				ASSERT_THAT(IsTrue(Chain.bWellFormed));
				ASSERT_THAT(IsTrue(Chain.Tags.IsEmpty()));
				ASSERT_THAT(AreEqual(EnsuringUpdate.AnimOps.Num(), 1));
				ASSERT_THAT(IsTrue(EnsuringUpdate.AnimOps[0] == Fixture.GetBaseAnimOp()));
				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierSpawns().IsEmpty()));
			});
	}

	TEST_METHOD(Refuse_InjectedDescThatMakesAModifierTree)
	{
		TestCommandBuilder
			.Do(TEXT("A shim that makes a modifier tree is refused, and the site takes its base back from the tree"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;

				FInstancedStruct Desc;
				Desc.InitializeAs<FUAFTestTreeInjectedModifierDesc>();
				Desc.GetMutable<FUAFTestTreeInjectedModifierDesc>().Outer.Tag = 1;
				Desc.GetMutable<FUAFTestTreeInjectedModifierDesc>().Inner.Tag = 2;
				Fixture.Spawn(MoveTemp(Desc));

				const FEnsuringUpdate EnsuringUpdate = Fixture.UpdateExpectingEnsure();
				ASSERT_THAT(IsTrue(EnsuringUpdate.NumEnsures > 0));

				// The update context destroys the tree.
				const FChain Chain = Fixture.GetChain();
				ASSERT_THAT(IsTrue(Chain.bWellFormed));
				ASSERT_THAT(IsTrue(Chain.Tags.IsEmpty()));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
				ASSERT_THAT(AreEqual(EnsuringUpdate.AnimOps.Num(), 1));
				ASSERT_THAT(IsTrue(EnsuringUpdate.AnimOps[0] == Fixture.GetBaseAnimOp()));
			});
	}

	TEST_METHOD(Refuse_InjectedDescThatHidesTheChainUnderANonModifier)
	{
		TestCommandBuilder
			.Do(TEXT("A shim that puts the chain under a node that is not a modifier is refused, and an older modifier still despawns"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;

				// An older modifier, whose despawn must still find the chain as the site keeps it.
				const int32 OlderSpan = Fixture.Spawn(MakeInjectedDesc(1));
				Fixture.Update();

				FInstancedStruct Desc;
				Desc.InitializeAs<FUAFTestHolderInjectedModifierDesc>();
				Desc.GetMutable<FUAFTestHolderInjectedModifierDesc>().Desc.Tag = 2;
				Fixture.Spawn(MoveTemp(Desc));

				const FEnsuringUpdate EnsuringUpdate = Fixture.UpdateExpectingEnsure();
				ASSERT_THAT(IsTrue(EnsuringUpdate.NumEnsures > 0));

				// The site takes its chain back from the holder, and the refused nodes are destroyed with the update.
				{
					const FChain Chain = Fixture.GetChain();
					ASSERT_THAT(IsTrue(Chain.bWellFormed));
					ASSERT_THAT(AreEqual(Chain.Tags.Num(), 1));
					ASSERT_THAT(AreEqual(Chain.Tags[0], 1));
				}
				ASSERT_THAT(AreEqual(FUAFTestInjectionSiteHolderNode::NumAlive, 0));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 1));

				// The older modifier leaves the site over its base again.
				Fixture.Despawn(OlderSpan);
				const TArray<FUAFAnimOp*> AnimOps = Fixture.GetSubGraphAnimOps(Fixture.Update());
				const FChain Chain = Fixture.GetChain();
				ASSERT_THAT(IsTrue(Chain.bWellFormed));
				ASSERT_THAT(IsTrue(Chain.Tags.IsEmpty()));
				ASSERT_THAT(AreEqual(AnimOps.Num(), 1));
				ASSERT_THAT(IsTrue(AnimOps[0] == Fixture.GetBaseAnimOp()));
			});
	}

	TEST_METHOD(Refuse_InjectedDescThatReturnsANonModifier)
	{
		TestCommandBuilder
			.Do(TEXT("A shim that returns a node that is not a modifier is refused, and the site takes its base back from that node"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;

				FInstancedStruct Desc;
				Desc.InitializeAs<FUAFTestNonModifierInjectedModifierDesc>();
				Fixture.Spawn(MoveTemp(Desc));

				const FEnsuringUpdate EnsuringUpdate = Fixture.UpdateExpectingEnsure();
				ASSERT_THAT(IsTrue(EnsuringUpdate.NumEnsures > 0));

				const FChain Chain = Fixture.GetChain();
				ASSERT_THAT(IsTrue(Chain.bWellFormed));
				ASSERT_THAT(IsTrue(Chain.Tags.IsEmpty()));
				ASSERT_THAT(AreEqual(FUAFTestInjectionSiteHolderNode::NumAlive, 0));
				ASSERT_THAT(AreEqual(EnsuringUpdate.AnimOps.Num(), 1));
				ASSERT_THAT(IsTrue(EnsuringUpdate.AnimOps[0] == Fixture.GetBaseAnimOp()));
			});
	}

	TEST_METHOD(Refuse_InjectedDescThatIgnoresTheChild)
	{
		TestCommandBuilder
			.Do(TEXT("A shim whose modifier does not take the child is refused, and the site keeps its base"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;

				FInstancedStruct Desc;
				Desc.InitializeAs<FUAFTestIgnoresChildInjectedModifierDesc>();
				Desc.GetMutable<FUAFTestIgnoresChildInjectedModifierDesc>().Desc.Tag = 1;
				Fixture.Spawn(MoveTemp(Desc));

				const FEnsuringUpdate EnsuringUpdate = Fixture.UpdateExpectingEnsure();
				ASSERT_THAT(IsTrue(EnsuringUpdate.NumEnsures > 0));

				// The modifier never took the base, and the update context destroys it.
				const FChain Chain = Fixture.GetChain();
				ASSERT_THAT(IsTrue(Chain.bWellFormed));
				ASSERT_THAT(IsTrue(Chain.Tags.IsEmpty()));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
				ASSERT_THAT(AreEqual(EnsuringUpdate.AnimOps.Num(), 1));
				ASSERT_THAT(IsTrue(EnsuringUpdate.AnimOps[0] == Fixture.GetBaseAnimOp()));
			});
	}

	TEST_METHOD(Refuse_InjectedDescThatMakesNoNode)
	{
		TestCommandBuilder
			.Do(TEXT("A shim that makes no node is refused, and the site keeps its base"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;

				// The base type does not implement CreateInstance, and returns null.
				FInstancedStruct Desc;
				Desc.InitializeAs<FUAFNotifyInjectedModifierDesc>();
				Fixture.Spawn(MoveTemp(Desc));

				const FEnsuringUpdate EnsuringUpdate = Fixture.UpdateExpectingEnsure();
				ASSERT_THAT(IsTrue(EnsuringUpdate.NumEnsures > 0));

				const FChain Chain = Fixture.GetChain();
				ASSERT_THAT(IsTrue(Chain.bWellFormed));
				ASSERT_THAT(IsTrue(Chain.Tags.IsEmpty()));
				ASSERT_THAT(AreEqual(EnsuringUpdate.AnimOps.Num(), 1));
				ASSERT_THAT(IsTrue(EnsuringUpdate.AnimOps[0] == Fixture.GetBaseAnimOp()));
				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierSpawns().IsEmpty()));
			});
	}

	TEST_METHOD(Refuse_RefusedAndValidRequestsInOneUpdate)
	{
		TestCommandBuilder
			.Do(TEXT("A refused request between two valid ones leaves both valid modifiers in the chain"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;

				// The site reads the queue from the back, so the refused request is handled between the two valid ones.
				Fixture.Spawn(MakeInjectedDesc(1));
				FInstancedStruct RefusedDesc;
				RefusedDesc.InitializeAs<FUAFTestTreeInjectedModifierDesc>();
				RefusedDesc.GetMutable<FUAFTestTreeInjectedModifierDesc>().Outer.Tag = 8;
				RefusedDesc.GetMutable<FUAFTestTreeInjectedModifierDesc>().Inner.Tag = 9;
				Fixture.Spawn(MoveTemp(RefusedDesc));
				Fixture.Spawn(MakeInjectedDesc(2));

				const FEnsuringUpdate EnsuringUpdate = Fixture.UpdateExpectingEnsure();
				ASSERT_THAT(IsTrue(EnsuringUpdate.NumEnsures > 0));

				// Both valid modifiers are in the chain, and the refused nodes are destroyed with the update.
				const FChain Chain = Fixture.GetChain();
				ASSERT_THAT(IsTrue(Chain.bWellFormed));
				ASSERT_THAT(AreEqual(Chain.Tags.Num(), 2));
				ASSERT_THAT(AreEqual(Chain.Tags[0], 1));
				ASSERT_THAT(AreEqual(Chain.Tags[1], 2));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 2));
				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierSpawns().IsEmpty()));
			});
	}

	TEST_METHOD(Base_ThatMakesNoNodeSpawnsNothing)
	{
		TestCommandBuilder
			.Do(TEXT("With no base, the site gives the null pose and leaves the request queued"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestInjectionSiteNoNodeDesc>());
				ASSERT_THAT(IsTrue(Fixture.BaseNode == nullptr));
				Fixture.Spawn(MakeInjectedDesc(1));

				const FEnsuringUpdate EnsuringUpdate = Fixture.UpdateExpectingEnsure();
				ASSERT_THAT(IsTrue(EnsuringUpdate.NumEnsures > 0));

				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
				ASSERT_THAT(AreEqual(EnsuringUpdate.AnimOps.Num(), 1));
				ASSERT_THAT(IsTrue(EnsuringUpdate.AnimOps[0] == FUAFNullAnimOp::Get()));
				ASSERT_THAT(AreEqual(Fixture.GetDispatcher().GetPendingModifierSpawns().Num(), 1));
			});
	}

	TEST_METHOD(Claim_RequestAimedAtAnotherSiteIsLeft)
	{
		TestCommandBuilder
			.Do(TEXT("A request aimed at another site stays queued, one aimed at this site is claimed"), [&]()
			{
				FSiteFixture Fixture;
				FSiteFixture OtherFixture;
				Fixture.Spawn(MakeInjectedDesc(1), OtherFixture.GetSite());
				Fixture.Spawn(MakeInjectedDesc(2), Fixture.GetSite());
				Fixture.Update();

				const FChain Chain = Fixture.GetChain();
				ASSERT_THAT(IsTrue(Chain.bWellFormed));
				ASSERT_THAT(AreEqual(Chain.Tags.Num(), 1));
				ASSERT_THAT(AreEqual(Chain.Tags[0], 2));

				const TArray<FUAFNotifyModifierSpawnRequest>& PendingModifierSpawns = Fixture.GetDispatcher().GetPendingModifierSpawns();
				ASSERT_THAT(AreEqual(PendingModifierSpawns.Num(), 1));
				ASSERT_THAT(IsTrue(PendingModifierSpawns[0].TargetInjectionSite == OtherFixture.GetSite()));
			});
	}

	TEST_METHOD(Claim_AimedRequestForAnotherTagIsNotClaimed)
	{
		TestCommandBuilder
			.Do(TEXT("A request aimed at this site for a tag it does not have stays queued, aimed at this site"), [&]()
			{
				FSiteFixture Fixture;
				Fixture.Spawn(MakeInjectedDesc(1), Fixture.GetSite(), GetUAFTestOtherInjectionSiteTag());
				Fixture.Update();

				ASSERT_THAT(IsTrue(Fixture.GetChain().Tags.IsEmpty()));

				const TArray<FUAFNotifyModifierSpawnRequest>& PendingModifierSpawns = Fixture.GetDispatcher().GetPendingModifierSpawns();
				ASSERT_THAT(AreEqual(PendingModifierSpawns.Num(), 1));
				ASSERT_THAT(IsTrue(PendingModifierSpawns[0].TargetInjectionSite == Fixture.GetSite()));
			});
	}

	TEST_METHOD(Destroy_UntargetsTheSpawnsAimedAtTheSite)
	{
		TestCommandBuilder
			.Do(TEXT("A dying site keeps the queued spawns aimed at it without their target, and leaves the untargeted ones and those aimed at another site"), [&]()
			{
				FSiteFixture Fixture;
				FSiteFixture OtherFixture;
				const void* OtherSite = OtherFixture.GetSite();
				const int32 AimedSpan = Fixture.Spawn(MakeInjectedDesc(1), Fixture.GetSite());
				const int32 UntargetedSpan = Fixture.Spawn(MakeInjectedDesc(2));
				const int32 OtherSpan = Fixture.Spawn(MakeInjectedDesc(3), OtherSite);
				Fixture.Destroy();

				const TArray<FUAFNotifyModifierSpawnRequest>& PendingModifierSpawns = Fixture.GetDispatcher().GetPendingModifierSpawns();
				ASSERT_THAT(AreEqual(PendingModifierSpawns.Num(), 3));

				const auto FindRequest = [&PendingModifierSpawns](int32 SpanId)
				{
					return PendingModifierSpawns.FindByPredicate([SpanId](const FUAFNotifyModifierSpawnRequest& Request) { return Request.SpanIdentity.GetNotifyInstanceID() == SpanId; });
				};

				const FUAFNotifyModifierSpawnRequest* AimedRequest = FindRequest(AimedSpan);
				const FUAFNotifyModifierSpawnRequest* UntargetedRequest = FindRequest(UntargetedSpan);
				const FUAFNotifyModifierSpawnRequest* OtherRequest = FindRequest(OtherSpan);
				ASSERT_THAT(IsTrue(AimedRequest != nullptr && AimedRequest->TargetInjectionSite == nullptr && AimedRequest->bTargetDestroyed));
				ASSERT_THAT(IsTrue(UntargetedRequest != nullptr && UntargetedRequest->TargetInjectionSite == nullptr && !UntargetedRequest->bTargetDestroyed));
				ASSERT_THAT(IsTrue(OtherRequest != nullptr && OtherRequest->TargetInjectionSite == OtherSite && !OtherRequest->bTargetDestroyed));
			});
	}

	TEST_METHOD(Destroy_AnotherGraphDoesNotClaimTheSpawnsAimedAtTheSite)
	{
		TestCommandBuilder
			.Do(TEXT("A spawn aimed at a site that dies is not claimed by a site with the same tag in another graph of the module, and its span end cancels it"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;

				// A second graph in the same module, with a site of the same tag.
				FUAFNotifyInjectionSiteAnimNodeDesc OtherSiteDesc;
				OtherSiteDesc.SiteTag = GetUAFTestInjectionSiteTag();
				OtherSiteDesc.Base.Build(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestInjectionSiteBaseDesc>(), {});
				FUAFAnimNodePtr OtherSite;
				{
					FUAFAnimGraphUpdateContext Context(nullptr, Fixture.ModuleInstance.Get(), Fixture.GCReferences, 0.0f);
					OtherSite = OtherSiteDesc.CreateInstance(Context);
				}
				ON_SCOPE_EXIT
				{
					// Releasing the last reference outside a live update context asserts.
					FUAFAnimGraphUpdateContext Context(nullptr, Fixture.ModuleInstance.Get(), Fixture.GCReferences, 0.0f);
					OtherSite = nullptr;
				};

				// The first graph's update destroys the site before it claims the spawn, then the second graph updates.
				const int32 Span = Fixture.Spawn(MakeInjectedDesc(1), Fixture.GetSite());
				Fixture.Destroy();
				{
					FUAFAnimGraphUpdateContext Context(nullptr, Fixture.ModuleInstance.Get(), Fixture.GCReferences, 0.0f);
					UpdateGraph(Context, *OtherSite);
				}

				ASSERT_THAT(IsFalse(OtherSite->GetChildAt(0)->IsModifier()));
				ASSERT_THAT(AreEqual(Fixture.GetDispatcher().GetPendingModifierSpawns().Num(), 1));

				// The span ends as a notify end does.
				FAnimNotifyEventReference SpanIdentity;
				SpanIdentity.SetNotifyInstanceID(Span);
				Fixture.GetDispatcher().RequestDespawnModifierNode(SpanIdentity);

				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierSpawns().IsEmpty()));
				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierDespawns().IsEmpty()));
			});
	}

	TEST_METHOD(Destroy_SpanEndAfterTheSiteDiesWithALiveModifierLeavesNoDespawn)
	{
		TestCommandBuilder
			.Do(TEXT("A site dies with a live modifier whose span is still open, as an implicit site does with its player: the later span end leaves nothing queued"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;
				const int32 Span = Fixture.Spawn(MakeInjectedDesc(1));
				Fixture.Update();
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 1));

				Fixture.Destroy();
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierDespawns().IsEmpty()));

				// The span ends any number of frames later, with no slot left to consume a despawn.
				FAnimNotifyEventReference SpanIdentity;
				SpanIdentity.SetNotifyInstanceID(Span);
				Fixture.GetDispatcher().RequestDespawnModifierNode(SpanIdentity);

				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierSpawns().IsEmpty()));
				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierDespawns().IsEmpty()));
			});
	}

	TEST_METHOD(Destroy_SpanEndAfterTheSiteDiesLeavesNoDespawn)
	{
		TestCommandBuilder
			.Do(TEXT("A site dies before it claims a spawn aimed at it, then the span ends: the request is cancelled and no despawn is left queued"), [&]()
			{
				using namespace UE::UAF;

				FSiteFixture Fixture;
				const int32 Span = Fixture.Spawn(MakeInjectedDesc(1), Fixture.GetSite());
				Fixture.Destroy();

				// The span ends as a notify end does, with nothing left to consume a despawn.
				FAnimNotifyEventReference SpanIdentity;
				SpanIdentity.SetNotifyInstanceID(Span);
				Fixture.GetDispatcher().RequestDespawnModifierNode(SpanIdentity);

				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierSpawns().IsEmpty()));
				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierDespawns().IsEmpty()));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
			});
	}
};

TEST_CLASS(FUAFNotifyInjectionSiteScopeTests, "Animation.UAF.NotifyHandler.InjectionSiteScope")
{
	// A graph made from a desc.
	struct FScopeFixture : UE::UAF::Tests::NotifyHandler::FAnimGraphFixture
	{
		explicit FScopeFixture(const UE::UAF::FUAFAnimNodeDescEx& InRootDesc)
		{
			Create(InRootDesc);
		}
	};

	// The injection site of each notify, by the id of the node that made it.
	struct FSitesById
	{
		TMap<int32, const void*> Sites;

		// Whether the predicted notifies carry the same sites as the current ones.
		bool bListsMatch = true;
	};

	static FSitesById EvaluateSites(const TArray<UE::UAF::FUAFAnimOp*>& AnimOps)
	{
		UE::UAF::FUAFNotifyEvaluationResult Result;
		UE::UAF::EvaluateNotifies(nullptr, AnimOps, Result);

		FSitesById SitesById;
		SitesById.bListsMatch = Result.Notifies.Num() == Result.PredictedNotifies.Num();
		for (int32 Index = 0; Index < Result.Notifies.Num(); ++Index)
		{
			const FUAFNotifyDispatchEntry& Entry = Result.Notifies[Index];
			SitesById.Sites.Add(Entry.Ref.GetNotifyInstanceID(), Entry.InjectionSite);
			SitesById.bListsMatch &= Result.PredictedNotifies.IsValidIndex(Index) && Result.PredictedNotifies[Index].InjectionSite == Entry.InjectionSite;
		}
		return SitesById;
	}

	static UE::UAF::FUAFAnimNodeDescEx MakeScopeNodeDesc(int32 Id, TArray<UE::UAF::FUAFAnimNodeDescEx> Children = {})
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
		Desc.InitializeAs<UE::UAF::FUAFTestScopeNodeDesc>();
		UE::UAF::FUAFTestScopeNodeDesc& ScopeDesc = Desc.GetMutable<UE::UAF::FUAFTestScopeNodeDesc>();
		ScopeDesc.Id = Id;
		ScopeDesc.Children = MoveTemp(Children);

		UE::UAF::FUAFAnimNodeDescEx DescEx;
		DescEx.SetBase(Desc);
		return DescEx;
	}

	static UE::UAF::FUAFAnimNodeDescEx MakeSiteDesc(const UE::UAF::FUAFAnimNodeDescEx& Base, const FGameplayTag& SiteTag = FGameplayTag())
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
		Desc.InitializeAs<UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc>();
		UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc& SiteDesc = Desc.GetMutable<UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc>();
		SiteDesc.SiteTag = SiteTag;
		SiteDesc.Base = Base;

		UE::UAF::FUAFAnimNodeDescEx DescEx;
		DescEx.SetBase(Desc);
		return DescEx;
	}

	TEST_METHOD(Scope_EntriesCarryTheirSite)
	{
		TestCommandBuilder
			.Do(TEXT("Notifies under a site carry it, a sibling and the parent's own AnimOp carry none"), [&]()
			{
				// 1 [ Site [ 2 ], 3 ]
				FScopeFixture Fixture(MakeScopeNodeDesc(1, { MakeSiteDesc(MakeScopeNodeDesc(2)), MakeScopeNodeDesc(3) }));
				const void* Site = Fixture.GetSite({ 0 });

				const FSitesById SitesById = EvaluateSites(Fixture.Update());
				ASSERT_THAT(IsTrue(SitesById.bListsMatch));
				ASSERT_THAT(AreEqual(SitesById.Sites.Num(), 3));
				ASSERT_THAT(IsTrue(SitesById.Sites.FindRef(2) == Site));
				ASSERT_THAT(IsTrue(SitesById.Sites.FindRef(3) == nullptr));
				ASSERT_THAT(IsTrue(SitesById.Sites.FindRef(1) == nullptr));
			});
	}

	TEST_METHOD(Scope_NestedSites_InnerRestoresOuter)
	{
		TestCommandBuilder
			.Do(TEXT("Notifies under an inner site carry it, a later sibling of the inner site carries the outer one"), [&]()
			{
				// Outer site [ 10 [ Inner site [ 11 ], 12 ] ]
				FScopeFixture Fixture(MakeSiteDesc(MakeScopeNodeDesc(10, { MakeSiteDesc(MakeScopeNodeDesc(11)), MakeScopeNodeDesc(12) })));
				const void* OuterSite = Fixture.GetSite({});
				const void* InnerSite = Fixture.GetSite({ 0, 0 });

				const FSitesById SitesById = EvaluateSites(Fixture.Update());
				ASSERT_THAT(IsTrue(SitesById.bListsMatch));
				ASSERT_THAT(AreEqual(SitesById.Sites.Num(), 3));
				ASSERT_THAT(IsTrue(SitesById.Sites.FindRef(11) == InnerSite));
				ASSERT_THAT(IsTrue(SitesById.Sites.FindRef(12) == OuterSite));
				ASSERT_THAT(IsTrue(SitesById.Sites.FindRef(10) == OuterSite));
			});
	}

	TEST_METHOD(Scope_SkippedSubtreeKeepsOuterScope)
	{
		TestCommandBuilder
			.Do(TEXT("A skip over a whole site drops its notifies, and later AnimOps stay in the enclosing scope"), [&]()
			{
				using namespace UE::UAF;

				// Outer site [ 20 [ Inner site [ 21 ], 22 ] ], with a skip over the push, the child and the pop of the inner site.
				FScopeFixture Fixture(MakeSiteDesc(MakeScopeNodeDesc(20, { MakeSiteDesc(MakeScopeNodeDesc(21)), MakeScopeNodeDesc(22) })));
				const void* OuterSite = Fixture.GetSite({});
				const FUAFAnimNode* InnerSite = Fixture.GetNode({ 0, 0 });

				TArray<FUAFAnimOp*> AnimOps = Fixture.Update();
				const int32 InnerPushIndex = AnimOps.IndexOfByKey(InnerSite->GetPreAnimOp());
				ASSERT_THAT(IsTrue(InnerPushIndex != INDEX_NONE));
				ASSERT_THAT(IsTrue(AnimOps.IsValidIndex(InnerPushIndex + 2) && AnimOps[InnerPushIndex + 2] == InnerSite->GetPostAnimOp()));

				FUAFSkipAnimOp SkipAnimOp;
				SkipAnimOp.SetNumAnimOpsToSkip(3);
				AnimOps.Insert(&SkipAnimOp, InnerPushIndex);

				const FSitesById SitesById = EvaluateSites(AnimOps);
				ASSERT_THAT(IsTrue(SitesById.bListsMatch));
				ASSERT_THAT(AreEqual(SitesById.Sites.Num(), 2));
				ASSERT_THAT(IsFalse(SitesById.Sites.Contains(21)));
				ASSERT_THAT(IsTrue(SitesById.Sites.FindRef(22) == OuterSite));
				ASSERT_THAT(IsTrue(SitesById.Sites.FindRef(20) == OuterSite));
			});
	}

	TEST_METHOD(Scope_AppendedNotifiesCarryTheirSite)
	{
		TestCommandBuilder
			.Do(TEXT("Notifies appended by FUAFAppendNotifiesAnimOp carry the site around it, and earlier notifies keep theirs"), [&]()
			{
				using namespace UE::UAF;

				// 0 [ 30, Site [ 31 ] ]: 30 runs before the site opens.
				FScopeFixture Fixture(MakeScopeNodeDesc(0, { MakeScopeNodeDesc(30), MakeSiteDesc(MakeScopeNodeDesc(31)) }));
				const FUAFAnimNode* SiteNode = Fixture.GetNode({ 1 });
				const void* Site = Fixture.GetSite({ 1 });

				// The append op runs right after the push of the site, as the op of a montage player does.
				TArray<FUAFAnimOp*> AnimOps = Fixture.Update();
				const int32 PushIndex = AnimOps.IndexOfByKey(SiteNode->GetPreAnimOp());
				ASSERT_THAT(IsTrue(PushIndex != INDEX_NONE));
				FUAFAppendNotifiesAnimOp AppendNotifiesAnimOp;
				FAnimNotifyEventReference Ref;
				Ref.SetNotifyInstanceID(32);
				AppendNotifiesAnimOp.AddNotify(Ref);
				AnimOps.Insert(&AppendNotifiesAnimOp, PushIndex + 1);

				const FSitesById SitesById = EvaluateSites(AnimOps);
				ASSERT_THAT(AreEqual(SitesById.Sites.Num(), 3));
				ASSERT_THAT(IsTrue(SitesById.Sites.FindRef(32) == Site));
				ASSERT_THAT(IsTrue(SitesById.Sites.FindRef(31) == Site));
				ASSERT_THAT(IsTrue(SitesById.Sites.FindRef(30) == nullptr));
			});
	}

	TEST_METHOD(Scope_SequencePlayerNotifiesCarryTheirSite)
	{
		TestCommandBuilder
			.Do(TEXT("The current and predicted notifies of a real sequence player under a site carry the site"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = CreateTransientAnimSequence(SkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
				ASSERT_THAT(IsNotNull(Sequence));

				// Tagged, so that no implicit site wraps the player and the authored site is the nearest one.
				UUAFTestSpawnModifierNotifyState* NotifyState = NewObject<UUAFTestSpawnModifierNotifyState>(Sequence);
				NotifyState->SiteTag = GetUAFTestInjectionSiteTag();
				AddUAFNotifyStateToSequence(Sequence, NotifyState, /*InStart=*/ 0.0f, /*InDuration=*/ 1.0f);

				TInstancedStruct<FUAFAnimNodeDesc> PlayerDesc;
				PlayerDesc.InitializeAs<FUAFSequencePlayerNodeDesc>();
				PlayerDesc.GetMutable<FUAFSequencePlayerNodeDesc>().Sequence = Sequence;
				FUAFAnimNodeDescEx Player;
				Player.SetBase(PlayerDesc);

				FScopeFixture Fixture(MakeSiteDesc(Player));
				const void* Site = Fixture.GetSite({});

				// The first update starts the player, the second plays inside the span.
				Fixture.Update(0.1f);
				FUAFNotifyEvaluationResult Result;
				EvaluateNotifies(nullptr, Fixture.Update(0.1f), Result);

				// Each notify of NotifyState must carry the site, and there must be at least one in each list.
				auto AllCarryTheSite = [NotifyState, Site](const TArray<FUAFNotifyDispatchEntry>& Notifies)
				{
					int32 NumFound = 0;
					for (const FUAFNotifyDispatchEntry& Entry : Notifies)
					{
						const FAnimNotifyEvent* Event = Entry.Ref.GetNotify();
						if (Event != nullptr && Event->NotifyStateClass == NotifyState)
						{
							if (Entry.InjectionSite != Site)
							{
								return false;
							}
							++NumFound;
						}
					}
					return NumFound > 0;
				};
				ASSERT_THAT(IsTrue(AllCarryTheSite(Result.Notifies)));
				ASSERT_THAT(IsTrue(AllCarryTheSite(Result.PredictedNotifies)));
			});
	}

	TEST_METHOD(Resolve_NestedSiteWithAnotherTag_FindsTheEnclosingSiteWithTheTag)
	{
		TestCommandBuilder
			.Do(TEXT("From an inner site, the nearest site with a tag is the outer site, which claims a request aimed at it on the next update"), [&]()
			{
				using namespace UE::UAF;

				// 40 [ Other site (tag) [ 42 ], Outer site (tag) [ Inner site (no tag) [ 41 ] ] ]
				// The other site updates first, so it would take the request if the request were not aimed at the outer site.
				const FGameplayTag Tag = GetUAFTestInjectionSiteTag();
				const FGameplayTag UnusedTag = UGameplayTagsManager::Get().AddNativeGameplayTag(TEXT("UAF.Test.InjectionSite.Unused"));
				FScopeFixture Fixture(MakeScopeNodeDesc(40, {
					MakeSiteDesc(MakeScopeNodeDesc(42), Tag),
					MakeSiteDesc(MakeSiteDesc(MakeScopeNodeDesc(41)), Tag) }));
				const FUAFAnimNode* OtherSite = Fixture.GetNode({ 0 });
				const FUAFAnimNode* OuterSite = Fixture.GetNode({ 1 });
				const FUAFNotifyInjectionSiteAnimNode* InnerSite = static_cast<const FUAFNotifyInjectionSiteAnimNode*>(Fixture.GetNode({ 1, 0 }));

				// The notify evaluation records the sites around each site, as dispatch then reads them.
				EvaluateSites(Fixture.Update());
				ASSERT_THAT(IsTrue(InnerSite->FindSiteWithTag(Tag) == Fixture.GetSite({ 1 })));
				// The empty tag names the implicit site of a player, which an authored site with no tag is not.
				ASSERT_THAT(IsTrue(InnerSite->FindSiteWithTag(FGameplayTag()) == nullptr));
				ASSERT_THAT(IsTrue(InnerSite->FindSiteWithTag(UnusedTag) == nullptr));

				FUAFNotifyModifierSpawnRequest Request;
				Request.NodeDesc.InitializeAs<FUAFTestNotifySpawnedInjectedModifierDesc>();
				Request.SpanIdentity.SetNotifyInstanceID(1);
				Request.SiteTag = Tag;
				Request.TargetInjectionSite = InnerSite->FindSiteWithTag(Tag);
				Fixture.GetDispatcher().GetPendingModifierSpawns().Add(MoveTemp(Request));

				Fixture.Update();
				ASSERT_THAT(IsTrue(Fixture.GetDispatcher().GetPendingModifierSpawns().IsEmpty()));
				ASSERT_THAT(IsTrue(OuterSite->GetChildAt(0)->IsModifier()));
				ASSERT_THAT(IsFalse(OtherSite->GetChildAt(0)->IsModifier()));
			});
	}
};

TEST_CLASS(FUAFImplicitInjectionSiteTests, "Animation.UAF.NotifyHandler.ImplicitSite")
{
	// Nodes built and updated directly in a module instance, as FUAFNotifyInjectionSiteTests does, for the implicit site made with a
	// player, how requests find and reach it, and the asset metadata that decides whether a player gets one.
	struct FImplicitFixture
	{
		TStrongObjectPtr<UUAFSystem> System;
		TSharedPtr<FAnimNextModuleInstance> ModuleInstance;
		UE::UAF::FUAFAnimNodeReferenceCollector GCReferences;
		TArray<UE::UAF::FUAFAnimNodePtr> Roots;

		FImplicitFixture()
		{
			System.Reset(NewObject<UUAFSystem>(GetTransientPackage()));
			ModuleInstance = MakeShared<FAnimNextModuleInstance>(System.Get(), nullptr, EAnimNextModuleInitMethod::None);
		}

		~FImplicitFixture()
		{
			// Releasing the last reference outside a live update context asserts.
			DestroyAll();
		}

		// Makes a root node inside a live update context and keeps it alive until the fixture dies.
		UE::UAF::FUAFAnimNode* Make(TFunctionRef<UE::UAF::FUAFAnimNodePtr(UE::UAF::FUAFAnimGraphUpdateContext&)> MakeNode)
		{
			UE::UAF::FUAFAnimGraphUpdateContext Context(nullptr, ModuleInstance.Get(), GCReferences, 0.0f);
			return Roots.Add_GetRef(MakeNode(Context)).GetReference();
		}

		TArray<UE::UAF::FUAFAnimOp*> Update(UE::UAF::FUAFAnimNode& Root, float DeltaTime = 0.0f)
		{
			UE::UAF::FUAFAnimGraphUpdateContext Context(nullptr, ModuleInstance.Get(), GCReferences, DeltaTime);
			return UE::UAF::UpdateGraph(Context, Root);
		}

		// Updates Root in steps of DeltaTime and returns the notifies it produced over all of them.
		// The notify evaluation also records the sites around each site, which FindSiteWithTag follows.
		UE::UAF::FUAFNotifyEvaluationResult UpdateAndEvaluateNotifies(UE::UAF::FUAFAnimNode& Root, int32 NumUpdates, float DeltaTime)
		{
			UE::UAF::FUAFNotifyEvaluationResult Result;
			for (int32 UpdateIndex = 0; UpdateIndex < NumUpdates; ++UpdateIndex)
			{
				const TArray<UE::UAF::FUAFAnimOp*> AnimOps = Update(Root, DeltaTime);
				UE::UAF::EvaluateNotifies(nullptr, AnimOps, Result);
			}
			return Result;
		}

		void DestroyAll()
		{
			if (!Roots.IsEmpty())
			{
				UE::UAF::FUAFAnimGraphUpdateContext Context(nullptr, ModuleInstance.Get(), GCReferences, 0.0f);
				Roots.Reset();
			}
		}

		FUAFNotifyDispatcherComponent& GetDispatcher() const
		{
			return ModuleInstance->GetOrAddComponent<FUAFNotifyDispatcherComponent>();
		}
	};

	static bool IsImplicitSite(const UE::UAF::FUAFAnimNode* Node)
	{
		const UE::UAF::FUAFNotifyInjectionSiteAnimNode* Site = AsInjectionSite(Node);
		return Site != nullptr && Site->IsImplicit();
	}

	static bool IsAuthoredSite(const UE::UAF::FUAFAnimNode* Node)
	{
		const UE::UAF::FUAFNotifyInjectionSiteAnimNode* Site = AsInjectionSite(Node);
		return Site != nullptr && !Site->IsImplicit();
	}

	// The number of test modifiers that a notify spawned at the site: those in the chain below it, down to the next site.
	static int32 NumSpawnedModifiersAt(const UE::UAF::FUAFAnimNode* Site)
	{
		int32 NumSpawned = 0;
		const UE::UAF::FUAFAnimNode* Node = Site;
		while (Node != nullptr && Node->GetNumChildren() == 1)
		{
			Node = Node->GetChildAt(0).GetReference();
			if (AsInjectionSite(Node) != nullptr)
			{
				break;
			}
			if (UE::UAF::FUAFTestNotifySpawnedModifierNode::GetLiveNodes().Contains(Node))
			{
				++NumSpawned;
			}
		}
		return NumSpawned;
	}

	// A player is a leaf and not a modifier.
	static bool IsLeafPlayer(const UE::UAF::FUAFAnimNode* Node)
	{
		return Node != nullptr && !Node->IsModifier() && Node->GetNumChildren() == 0;
	}

	// A sequence with one spawn state per tag in InSpawnSiteTags, each on the span [0.3, 0.6].
	static UAnimSequence* MakeSequence(USkeletalMesh* InSkeletalMesh, TConstArrayView<FGameplayTag> InSpawnSiteTags)
	{
		using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

		UAnimSequence* Sequence = CreateTransientAnimSequence(InSkeletalMesh->GetSkeleton(), /*Duration=*/ 2.0f, /*Fps=*/ 30);
		for (const FGameplayTag& SiteTag : InSpawnSiteTags)
		{
			UUAFTestSpawnModifierNotifyState* NotifyState = NewObject<UUAFTestSpawnModifierNotifyState>(Sequence);
			NotifyState->SiteTag = SiteTag;
			AddUAFNotifyStateToSequence(Sequence, NotifyState, /*InStart=*/ 0.3f, /*InDuration=*/ 0.3f);
		}
		return Sequence;
	}

	// The desc path of a sequence player, which ends in MakeAnimNode: the player is wrapped when its sequence carries the flag.
	static UE::UAF::FUAFAnimNodePtr MakeSequencePlayer(UE::UAF::FUAFAnimGraphUpdateContext& Context, UAnimSequence* Sequence)
	{
		UE::UAF::FUAFSequencePlayerNodeDesc Desc;
		Desc.Sequence = Sequence;
		Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
		return Desc.CreateInstance(Context);
	}

	// A modifier that goes inside the implicit site of the player it is created with, as the mirror node does.
	struct FUAFTestInsideSiteModifierNode : public UE::UAF::FUAFModifierAnimNode
	{
		FUAFTestInsideSiteModifierNode(UE::UAF::FUAFAnimGraphUpdateContext& Context, const UE::UAF::FUAFAnimNodePtr& Child)
			: FUAFModifierAnimNode(Context)
		{
			InitializeAs<FUAFTestInsideSiteModifierNode>(Context);
			InitializeModifier(Context, Child);
		}

		static void PostMakeAnimNode(UE::UAF::FUAFAnimGraphUpdateContext& Context, UE::UAF::FUAFAnimNodePtr& InOutNode)
		{
			UE::UAF::Notify::MoveInsideNodeBundleInjectionSite(Context, InOutNode);
		}
	};

	// A node that decides for itself whether it needs a site, as the AnimGen controller does, with no asset involved.
	struct FUAFTestOptInNode : public UE::UAF::FUAFNullPoseNode
	{
		FUAFTestOptInNode(UE::UAF::FUAFAnimGraphUpdateContext& Context, bool bInNeedsSite)
			: FUAFNullPoseNode(Context)
			, bNeedsSite(bInNeedsSite)
		{
			InitializeAs<FUAFTestOptInNode>(Context);
		}

		static void PostMakeAnimNode(UE::UAF::FUAFAnimGraphUpdateContext& Context, UE::UAF::FUAFAnimNodePtr& InOutNode)
		{
			if (static_cast<const FUAFTestOptInNode*>(InOutNode.GetReference())->bNeedsSite)
			{
				UE::UAF::Notify::WrapWithImplicitInjectionSite(Context, InOutNode);
			}
		}

		bool bNeedsSite = false;
	};

	// A two second composite with one segment playing Segment in full.
	static UAnimComposite* MakeComposite(USkeletalMesh* InSkeletalMesh, UAnimSequenceBase* Segment)
	{
		UAnimComposite* Composite = NewObject<UAnimComposite>(GetTransientPackage(), NAME_None, RF_Transient);
		Composite->SetSkeleton(InSkeletalMesh->GetSkeleton());
		IAnimationDataController& Controller = Composite->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFImplicitSiteTest", "Composite", "Setup composite"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(30, 1), false);
		Controller.SetNumberOfFrames(60, false);
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);

		FAnimSegment& AnimSegment = Composite->AnimationTrack.AnimSegments.AddDefaulted_GetRef();
		AnimSegment.SetAnimReference(Segment);
		AnimSegment.StartPos = 0.0f;
		AnimSegment.AnimStartTime = 0.0f;
		AnimSegment.AnimEndTime = 2.0f;
		AnimSegment.AnimPlayRate = 1.0f;
		AnimSegment.LoopingCount = 1;
		return Composite;
	}

	// Removes the UUAFNotifyAssetInfo that building the asset recorded, for paths that must start without one.
	static void StripNotifyAssetInfo(UAnimationAsset& Asset)
	{
		if (UUAFNotifyAssetInfo* AssetInfo = Asset.FindMetaDataByClass<UUAFNotifyAssetInfo>())
		{
			Asset.RemoveMetaData(AssetInfo);
		}
	}

	// Calls a UAnimationBlueprintLibrary function by name, as a script does, without linking its module into this suite.
	// FillParams writes the arguments; OutReturnedObject receives an object return value when asked for.
	static bool CallAnimationLibrary(const TCHAR* FunctionName, TFunctionRef<void(UFunction&, void*)> FillParams, UObject** OutReturnedObject = nullptr)
	{
		FModuleManager::Get().LoadModuleChecked(TEXT("AnimationBlueprintLibrary"));
		UClass* LibraryClass = FindObject<UClass>(nullptr, TEXT("/Script/AnimationBlueprintLibrary.AnimationBlueprintLibrary"));
		UFunction* Function = LibraryClass != nullptr ? LibraryClass->FindFunctionByName(FunctionName) : nullptr;
		if (Function == nullptr)
		{
			return false;
		}

		FStructOnScope Params(Function);
		FillParams(*Function, Params.GetStructMemory());
		LibraryClass->GetDefaultObject()->ProcessEvent(Function, Params.GetStructMemory());

		if (OutReturnedObject != nullptr)
		{
			const FObjectPropertyBase* ReturnProperty = CastField<FObjectPropertyBase>(Function->GetReturnProperty());
			*OutReturnedObject = ReturnProperty != nullptr ? ReturnProperty->GetObjectPropertyValue_InContainer(Params.GetStructMemory()) : nullptr;
		}
		return true;
	}

	template<typename PropertyType, typename ValueType>
	static void SetLibraryParam(UFunction& Function, void* Params, const TCHAR* Name, const ValueType& Value)
	{
		CastFieldChecked<PropertyType>(Function.FindPropertyByName(Name))->SetPropertyValue_InContainer(Params, Value);
	}

	static void SetLibraryObjectParam(UFunction& Function, void* Params, const TCHAR* Name, UObject* Value)
	{
		CastFieldChecked<FObjectPropertyBase>(Function.FindPropertyByName(Name))->SetObjectPropertyValue_InContainer(Params, Value);
	}

	// A player made without MakeAnimNode, which no site wraps.
	static UE::UAF::FUAFAnimNodePtr MakeBareSequencePlayer(UE::UAF::FUAFAnimGraphUpdateContext& Context, UAnimSequence* Sequence)
	{
		constexpr bool bAddRef = false;
		return UE::UAF::FUAFAnimNodePtr(new UE::UAF::FUAFSequencePlayerNode(Context, Sequence, UE::UAF::EAnimAssetLoopMode::ForceLoop), bAddRef);
	}

	// An authored site with InSiteTag over the desc path of a sequence player.
	static UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc MakeAuthoredSiteDesc(const FGameplayTag& InSiteTag, UAnimSequence* Sequence)
	{
		UE::UAF::FUAFNotifyInjectionSiteAnimNodeDesc AuthoredDesc;
		AuthoredDesc.SiteTag = InSiteTag;
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> PlayerDesc;
		PlayerDesc.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
		PlayerDesc.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>().Sequence = Sequence;
		AuthoredDesc.Base.Build(PlayerDesc, {});
		return AuthoredDesc;
	}

	// A spawn request as the handler queues it, aimed at TargetSite or at no site.
	static FUAFNotifyModifierSpawnRequest MakeRequest(int32 SpanId, int32 Tag, const FGameplayTag& SiteTag, const void* TargetSite)
	{
		FUAFNotifyModifierSpawnRequest Request;
		Request.SiteTag = SiteTag;
		Request.TargetInjectionSite = TargetSite;
		Request.NodeDesc.InitializeAs<UE::UAF::FUAFTestNotifySpawnedInjectedModifierDesc>();
		Request.NodeDesc.GetMutable<UE::UAF::FUAFTestNotifySpawnedInjectedModifierDesc>().Desc.Tag = Tag;
		Request.SpanIdentity.SetNotifyInstanceID(SpanId);
		return Request;
	}

	// The address that notifies and requests carry for Site.
	static const void* GetSiteAddress(const UE::UAF::FUAFAnimNode* Site)
	{
		return AsInjectionSite(Site);
	}

	BEFORE_EACH()
	{
		UE::UAF::FUAFTestNotifySpawnedModifierNode::ResetCounters();
	}

	TEST_METHOD(Create_PlayerWithoutSpawnNotifiesIsNotWrapped)
	{
		TestCommandBuilder
			.Do(TEXT("A sequence without untagged spawn notifies gets a bare player, tagged spawn states included"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Plain = MakeSequence(SkeletalMesh, {});
				UAnimSequence* TaggedOnly = MakeSequence(SkeletalMesh, { GetUAFTestInjectionSiteTag() });

				FImplicitFixture Fixture;
				const FUAFAnimNode* PlainRoot = Fixture.Make([Plain](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeSequencePlayer(Context, Plain);
				});
				const FUAFAnimNode* TaggedRoot = Fixture.Make([TaggedOnly](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeSequencePlayer(Context, TaggedOnly);
				});
				ASSERT_THAT(IsTrue(IsLeafPlayer(PlainRoot)));
				ASSERT_THAT(IsTrue(IsLeafPlayer(TaggedRoot)));
			});
	}

	TEST_METHOD(Create_PlayerWithUntaggedSpawnNotifyIsWrapped)
	{
		TestCommandBuilder
			.Do(TEXT("The desc and the asset factory wrap a player in an implicit site when its sequence has an untagged spawn notify"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });

				FImplicitFixture Fixture;
				const FUAFAnimNode* FromDesc = Fixture.Make([Sequence](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeSequencePlayer(Context, Sequence);
				});
				const FUAFAnimNode* FromFactory = Fixture.Make([Sequence](FUAFAnimGraphUpdateContext& Context)
				{
					return FUAFAnimNodeFactory::CreateUAFAnimNodeFromObject(Sequence, Context);
				});

				for (const FUAFAnimNode* Root : { FromDesc, FromFactory })
				{
					ASSERT_THAT(IsTrue(IsImplicitSite(Root)));
					ASSERT_THAT(IsTrue(Root->IsModifier()));
					ASSERT_THAT(AreEqual(Root->GetNumChildren(), 1));
					ASSERT_THAT(IsTrue(IsLeafPlayer(Root->GetChildAt(0).GetReference())));
					ASSERT_THAT(AreEqual(NumSpawnedModifiersAt(Root), 0));

					// The implicit site is transparent to searches that stop at non-modifiers.
					ASSERT_THAT(IsTrue(Root->GetChildAt(0)->GetParent(EUAFAnimNodeSearchMode::StopAtNonModifier) == nullptr));
				}

				// Interface searches pass through the site to the player, with either search mode.
				ASSERT_THAT(IsNotNull(FromDesc->FindInterface<IUAFAnimNodeTimeline>()));
				ASSERT_THAT(IsNotNull(FromDesc->FindInterface<IUAFAnimNodeTimeline>(EUAFAnimNodeSearchMode::StopAtNonModifier)));
			});
	}

	TEST_METHOD(Create_AuthoredSiteOverPlayerKeepsTheImplicitSiteBetween)
	{
		TestCommandBuilder
			.Do(TEXT("An authored site whose base is a player with an untagged spawn notify holds the implicit site, which holds the player"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });
				const FUAFNotifyInjectionSiteAnimNodeDesc AuthoredDesc = MakeAuthoredSiteDesc(GetUAFTestInjectionSiteTag(), Sequence);

				FImplicitFixture Fixture;
				const FUAFAnimNode* Authored = Fixture.Make([&AuthoredDesc](FUAFAnimGraphUpdateContext& Context)
				{
					return AuthoredDesc.CreateInstance(Context);
				});

				// The authored site is not a modifier and not implicit.
				ASSERT_THAT(IsTrue(IsAuthoredSite(Authored)));
				ASSERT_THAT(IsFalse(Authored->IsModifier()));
				ASSERT_THAT(AreEqual(Authored->GetNumChildren(), 1));
				ASSERT_THAT(IsTrue(IsImplicitSite(Authored->GetChildAt(0).GetReference())));
				ASSERT_THAT(IsTrue(IsLeafPlayer(Authored->GetChildAt(0)->GetChildAt(0).GetReference())));
			});
	}

	TEST_METHOD(Create_CompositeWithFlaggedSegmentIsWrapped)
	{
		TestCommandBuilder
			.Do(TEXT("A composite whose segment sequence carries the flag is wrapped from its desc and from the factory, and one without is not"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				UAnimComposite* WithSpawn = MakeComposite(SkeletalMesh, MakeSequence(SkeletalMesh, { FGameplayTag() }));
				UAnimComposite* WithoutSpawn = MakeComposite(SkeletalMesh, MakeSequence(SkeletalMesh, {}));
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*WithSpawn)));
				ASSERT_THAT(IsFalse(Notify::NeedsImplicitInjectionSite(*WithoutSpawn)));

				FImplicitFixture Fixture;
				auto MakeCompositePlayer = [](FUAFAnimGraphUpdateContext& Context, UAnimComposite* Composite)
				{
					FUAFCompositePlayerNodeDesc Desc;
					Desc.Composite = Composite;
					return Desc.CreateInstance(Context);
				};
				const FUAFAnimNode* Wrapped = Fixture.Make([&MakeCompositePlayer, WithSpawn](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeCompositePlayer(Context, WithSpawn);
				});
				const FUAFAnimNode* Bare = Fixture.Make([&MakeCompositePlayer, WithoutSpawn](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeCompositePlayer(Context, WithoutSpawn);
				});
				const FUAFAnimNode* FromFactory = Fixture.Make([WithSpawn](FUAFAnimGraphUpdateContext& Context)
				{
					return FUAFAnimNodeFactory::CreateUAFAnimNodeFromObject(WithSpawn, Context);
				});
				ASSERT_THAT(IsTrue(IsImplicitSite(Wrapped)));
				ASSERT_THAT(IsTrue(IsLeafPlayer(Bare)));
				ASSERT_THAT(IsTrue(IsImplicitSite(FromFactory)));
			});
	}

	TEST_METHOD(Create_WrapperDescDoesNotDoubleWrap)
	{
		TestCommandBuilder
			.Do(TEXT("A modifier desc over a flagged player gives one site, under the modifier and over the player, not one per desc level"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });

				FUAFScalePlayRateNodeDesc Desc;
				Desc.Input.InitializeAs<FUAFSequencePlayerNodeDesc>().Sequence = Sequence;

				FImplicitFixture Fixture;
				const FUAFAnimNode* Root = Fixture.Make([&Desc](FUAFAnimGraphUpdateContext& Context)
				{
					return Desc.CreateInstance(Context);
				});

				ASSERT_THAT(IsNull(AsInjectionSite(Root)));
				ASSERT_THAT(IsTrue(IsImplicitSite(Root->GetChildAt(0).GetReference())));

				int32 NumSites = 0;
				const FUAFAnimNode* Leaf = Root;
				while (Leaf != nullptr && Leaf->GetNumChildren() == 1)
				{
					NumSites += AsInjectionSite(Leaf) != nullptr ? 1 : 0;
					Leaf = Leaf->GetChildAt(0).GetReference();
				}
				ASSERT_THAT(AreEqual(NumSites, 1));
				ASSERT_THAT(IsTrue(IsLeafPlayer(Leaf)));
			});
	}

	TEST_METHOD(Create_NodeOptInWithoutAssetIsWrapped)
	{
		TestCommandBuilder
			.Do(TEXT("A node type that answers NeedsImplicitInjectionSite is wrapped on its word, with no asset in play"), [&]()
			{
				using namespace UE::UAF;

				FImplicitFixture Fixture;
				const FUAFAnimNode* Wrapped = Fixture.Make([](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeAnimNode<FUAFTestOptInNode>(Context, true);
				});
				const FUAFAnimNode* Bare = Fixture.Make([](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeAnimNode<FUAFTestOptInNode>(Context, false);
				});
				ASSERT_THAT(IsTrue(IsImplicitSite(Wrapped)));
				ASSERT_THAT(AreEqual(Wrapped->GetNumChildren(), 1));
				ASSERT_THAT(IsNull(AsInjectionSite(Bare)));
			});
	}

	TEST_METHOD(Create_DirectConstructionIsNotWrapped)
	{
		TestCommandBuilder
			.Do(TEXT("Only MakeAnimNode adds the site: a player constructed directly stays bare whatever its sequence carries"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Sequence)));

				FImplicitFixture Fixture;
				const FUAFAnimNode* Root = Fixture.Make([Sequence](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeBareSequencePlayer(Context, Sequence);
				});
				ASSERT_THAT(IsTrue(IsLeafPlayer(Root)));
			});
	}

	TEST_METHOD(Create_ModifierJoinsTheNodeBundle)
	{
		TestCommandBuilder
			.Do(TEXT("A modifier made with a flagged player inside a node bundle goes inside the site, and spawned modifiers pick their side of it"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });

				FImplicitFixture Fixture;

				// No scope: nobody said the two nodes belong together, so the modifier stays above the site.
				const FUAFAnimNode* Unscoped = Fixture.Make([Sequence](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeAnimNode<FUAFTestInsideSiteModifierNode>(Context, MakeSequencePlayer(Context, Sequence));
				});
				ASSERT_THAT(IsNull(AsInjectionSite(Unscoped)));
				ASSERT_THAT(IsTrue(IsImplicitSite(Unscoped->GetChildAt(0).GetReference())));

				// With a scope: Site > Modifier > Player.
				FUAFAnimNode* Root = Fixture.Make([Sequence](FUAFAnimGraphUpdateContext& Context)
				{
					FUAFNodeBundleScope NodeBundle;
					TUAFScopedTypeGuard<FUAFNodeBundleScope> NodeBundleGuard(Context, &NodeBundle);
					return MakeAnimNode<FUAFTestInsideSiteModifierNode>(Context, MakeSequencePlayer(Context, Sequence));
				});
				ASSERT_THAT(IsTrue(IsImplicitSite(Root)));
				const FUAFAnimNode* InsideModifier = Root->GetChildAt(0).GetReference();
				ASSERT_THAT(IsNull(AsInjectionSite(InsideModifier)));
				ASSERT_THAT(IsTrue(InsideModifier->IsModifier()));
				ASSERT_THAT(IsTrue(IsLeafPlayer(InsideModifier->GetChildAt(0).GetReference())));

				// The order the bundle is built in does not matter: a modifier that does not join, added first, stays above the site.
				const FUAFAnimNode* OtherOrder = Fixture.Make([Sequence](FUAFAnimGraphUpdateContext& Context)
				{
					FUAFNodeBundleScope NodeBundle;
					TUAFScopedTypeGuard<FUAFNodeBundleScope> NodeBundleGuard(Context, &NodeBundle);
					FUAFAnimNodePtr Node = MakeSequencePlayer(Context, Sequence);
					Node = MakeAnimNodeWithDesc<FUAFScalePlayRateNode>(Context, FUAFScalePlayRateNodeDesc(), Node);
					return MakeAnimNode<FUAFTestInsideSiteModifierNode>(Context, Node);
				});
				ASSERT_THAT(IsNull(AsInjectionSite(OtherOrder)));
				ASSERT_THAT(IsNotNull(OtherOrder->FindInterface<IUAFAnimNodeScalePlayRate>(EUAFAnimNodeSearchMode::StopAtNonModifier)));
				const FUAFAnimNode* OtherOrderSite = OtherOrder->GetChildAt(0).GetReference();
				ASSERT_THAT(IsTrue(IsImplicitSite(OtherOrderSite)));
				ASSERT_THAT(IsNull(AsInjectionSite(OtherOrderSite->GetChildAt(0).GetReference())));
				ASSERT_THAT(IsTrue(IsLeafPlayer(OtherOrderSite->GetChildAt(0)->GetChildAt(0).GetReference())));

				// The tags of the spawned modifiers from the site down, with 0 for the modifier made with the player.
				auto ReadChain = [Root, InsideModifier]()
				{
					TArray<int32> Tags;
					const FUAFAnimNode* Node = Root->GetChildAt(0).GetReference();
					while (Node != nullptr)
					{
						if (const int32* Tag = FUAFTestNotifySpawnedModifierNode::GetLiveNodes().Find(Node))
						{
							Tags.Add(*Tag);
						}
						else if (Node == InsideModifier)
						{
							Tags.Add(0);
						}
						Node = Node->GetNumChildren() == 1 ? Node->GetChildAt(0).GetReference() : nullptr;
					}
					return Tags;
				};

				// A modifier spawned at the site goes directly below it, so it runs after the modifier made with the player.
				Fixture.GetDispatcher().RequestSpawnModifierNode(MakeRequest(/*SpanId*/ 7, /*Tag*/ 1, FGameplayTag(), GetSiteAddress(Root)));
				Fixture.Update(*Root);
				ASSERT_THAT(AreEqual(NumSpawnedModifiersAt(Root), 1));
				ASSERT_THAT(IsTrue(ReadChain() == TArray<int32>({ 1, 0 })));

				// It leaves when its span ends, and the chain is as it was made.
				FAnimNotifyEventReference SpanIdentity;
				SpanIdentity.SetNotifyInstanceID(7);
				Fixture.GetDispatcher().RequestDespawnModifierNode(SpanIdentity);
				Fixture.Update(*Root);
				ASSERT_THAT(AreEqual(NumSpawnedModifiersAt(Root), 0));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
				ASSERT_THAT(IsTrue(Root->GetChildAt(0).GetReference() == InsideModifier));
				ASSERT_THAT(IsTrue(IsLeafPlayer(InsideModifier->GetChildAt(0).GetReference())));
			});
	}

	TEST_METHOD(Create_BlendSpaceSampleModifierGoesInsideTheSampleSite)
	{
		TestCommandBuilder
			.Do(TEXT("A mirror made over a blend space in one bundle goes over each sample, inside the implicit site of that sample"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });

				// Both samples play the sequence, so any sample point plays it
				UBlendSpace1D* BlendSpace = NewObject<UBlendSpace1D>(GetTransientPackage(), NAME_None, RF_Transient);
				BlendSpace->SetSkeleton(SkeletalMesh->GetSkeleton());
				UBlendSpaceController* Controller = UBlendSpaceScriptingLibrary::GetController(BlendSpace);
				Controller->AddAnimationSample(Sequence, FVector(0.0, 0.0, 0.0), false);
				Controller->AddAnimationSample(Sequence, FVector(100.0, 0.0, 0.0), false);

				FImplicitFixture Fixture;
				FUAFAnimNode* Root = Fixture.Make([BlendSpace](FUAFAnimGraphUpdateContext& Context)
				{
					// As motion matching does: a bundle around the player and the mirror made over it
					FUAFNodeBundleScope NodeBundle;
					TUAFScopedTypeGuard<FUAFNodeBundleScope> NodeBundleGuard(Context, &NodeBundle);

					FUAFBlendSpacePlayerNodeDesc BlendSpaceDesc;
					BlendSpaceDesc.BlendSpace = FBindableObject(BlendSpace);
					const FUAFAnimNodePtr BlendSpacePlayer = MakeAnimNodeWithDesc<FUAFBlendSpacePlayerNode>(Context, BlendSpaceDesc);
					return MakeAnimNodeWithDesc<FUAFMirrorNode>(Context, FUAFMirrorNodeDesc(), BlendSpacePlayer);
				});

				// The mirror handed itself to the blend space and left, so the blend space is what its creator holds
				const FUAFAnimNode* BlendSpaceNode = Root;
				ASSERT_THAT(IsNull(AsInjectionSite(BlendSpaceNode)));
				ASSERT_THAT(IsFalse(BlendSpaceNode->IsModifier()));
				ASSERT_THAT(IsNotNull(BlendSpaceNode->FindInterface<IUAFAnimNodeBlendSpacePlayer>()));

				// The active samples become children on update. Each is PlayRate > Site > Mirror > Player.
				Fixture.Update(*Root);
				ASSERT_THAT(IsTrue(BlendSpaceNode->GetNumChildren() > 0));
				for (int32 ChildIndex = 0; ChildIndex < BlendSpaceNode->GetNumChildren(); ++ChildIndex)
				{
					const FUAFAnimNode* SampleRoot = BlendSpaceNode->GetChildAt(ChildIndex).GetReference();
					ASSERT_THAT(IsNotNull(SampleRoot));
					ASSERT_THAT(IsNull(AsInjectionSite(SampleRoot)));

					const FUAFAnimNode* SampleSite = SampleRoot->GetChildAt(0).GetReference();
					ASSERT_THAT(IsTrue(IsImplicitSite(SampleSite)));

					const FUAFAnimNode* SampleModifier = SampleSite->GetChildAt(0).GetReference();
					ASSERT_THAT(IsNotNull(SampleModifier));
					ASSERT_THAT(IsTrue(SampleModifier->IsModifier()));
					ASSERT_THAT(IsNull(AsInjectionSite(SampleModifier)));
					ASSERT_THAT(IsTrue(IsLeafPlayer(SampleModifier->GetChildAt(0).GetReference())));
				}

				// A sample with no site: the mirror stays over the sample. Each is Mirror > PlayRate > Player.
				UAnimSequence* PlainSequence = MakeSequence(SkeletalMesh, {});
				UBlendSpace1D* PlainBlendSpace = NewObject<UBlendSpace1D>(GetTransientPackage(), NAME_None, RF_Transient);
				PlainBlendSpace->SetSkeleton(SkeletalMesh->GetSkeleton());
				UBlendSpaceController* PlainController = UBlendSpaceScriptingLibrary::GetController(PlainBlendSpace);
				PlainController->AddAnimationSample(PlainSequence, FVector(0.0, 0.0, 0.0), false);
				PlainController->AddAnimationSample(PlainSequence, FVector(100.0, 0.0, 0.0), false);

				FUAFAnimNode* PlainRoot = Fixture.Make([PlainBlendSpace](FUAFAnimGraphUpdateContext& Context)
				{
					FUAFNodeBundleScope NodeBundle;
					TUAFScopedTypeGuard<FUAFNodeBundleScope> NodeBundleGuard(Context, &NodeBundle);

					FUAFBlendSpacePlayerNodeDesc BlendSpaceDesc;
					BlendSpaceDesc.BlendSpace = FBindableObject(PlainBlendSpace);
					const FUAFAnimNodePtr BlendSpacePlayer = MakeAnimNodeWithDesc<FUAFBlendSpacePlayerNode>(Context, BlendSpaceDesc);
					return MakeAnimNodeWithDesc<FUAFMirrorNode>(Context, FUAFMirrorNodeDesc(), BlendSpacePlayer);
				});
				ASSERT_THAT(IsFalse(PlainRoot->IsModifier()));

				Fixture.Update(*PlainRoot);
				ASSERT_THAT(IsTrue(PlainRoot->GetNumChildren() > 0));
				for (int32 ChildIndex = 0; ChildIndex < PlainRoot->GetNumChildren(); ++ChildIndex)
				{
					const FUAFAnimNode* SampleMirror = PlainRoot->GetChildAt(ChildIndex).GetReference();
					ASSERT_THAT(IsNotNull(SampleMirror));
					ASSERT_THAT(IsTrue(SampleMirror->IsModifier()));
					ASSERT_THAT(IsNull(AsInjectionSite(SampleMirror)));

					const FUAFAnimNode* SamplePlayRate = SampleMirror->GetChildAt(0).GetReference();
					ASSERT_THAT(IsNotNull(SamplePlayRate));
					ASSERT_THAT(IsTrue(SamplePlayRate->IsModifier()));
					ASSERT_THAT(IsNull(AsInjectionSite(SamplePlayRate)));
					ASSERT_THAT(IsTrue(IsLeafPlayer(SamplePlayRate->GetChildAt(0).GetReference())));
				}
			});
	}

	TEST_METHOD(Create_MirrorLeavesOnlyForTheBlendSpaceItIsOver)
	{
		TestCommandBuilder
			.Do(TEXT("A mirror stays over a graph that has a blend space deeper in it, and a mirror desc with an Input makes its sample mirrors without one"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });

				UBlendSpace1D* BlendSpace = NewObject<UBlendSpace1D>(GetTransientPackage(), NAME_None, RF_Transient);
				BlendSpace->SetSkeleton(SkeletalMesh->GetSkeleton());
				UBlendSpaceController* Controller = UBlendSpaceScriptingLibrary::GetController(BlendSpace);
				Controller->AddAnimationSample(Sequence, FVector(0.0, 0.0, 0.0), false);
				Controller->AddAnimationSample(Sequence, FVector(100.0, 0.0, 0.0), false);

				TInstancedStruct<FUAFAnimNodeDesc> BlendSpaceDesc;
				BlendSpaceDesc.InitializeAs<FUAFBlendSpacePlayerNodeDesc>().BlendSpace = FBindableObject(BlendSpace);

				// A graph: a blend of the blend space and a sequence player. The descs outlive the nodes made from them.
				TInstancedStruct<FUAFAnimNodeDesc> GraphDesc;
				FUAFTwoWayBlendDesc& Blend = GraphDesc.InitializeAs<FUAFTwoWayBlendDesc>();
				Blend.InputA.SetBase(BlendSpaceDesc);
				TInstancedStruct<FUAFAnimNodeDesc> SequenceDesc;
				FUAFSequencePlayerNodeDesc& SequencePlayerDesc = SequenceDesc.InitializeAs<FUAFSequencePlayerNodeDesc>();
				SequencePlayerDesc.Sequence = Sequence;
				SequencePlayerDesc.LoopMode = EAnimAssetLoopMode::ForceLoop;
				Blend.InputB.SetBase(SequenceDesc);
				Blend.Alpha.SetConstantValue(0.5f);
				Blend.bSyncPhase = false;

				// An authored mirror: its desc names the blend space as its Input
				TInstancedStruct<FUAFAnimNodeDesc> AuthoredMirrorDesc;
				AuthoredMirrorDesc.InitializeAs<FUAFMirrorNodeDesc>().Input = BlendSpaceDesc;

				FImplicitFixture Fixture;

				// The blend space is in the bundle, but it is not what the mirror is over, so the mirror stays over the whole graph
				const FUAFAnimNode* GraphRoot = Fixture.Make([&GraphDesc](FUAFAnimGraphUpdateContext& Context)
				{
					FUAFNodeBundleScope NodeBundle;
					TUAFScopedTypeGuard<FUAFNodeBundleScope> NodeBundleGuard(Context, &NodeBundle);

					const FUAFAnimNodePtr Graph = GraphDesc.Get().CreateInstance(Context);
					return MakeAnimNodeWithDesc<FUAFMirrorNode>(Context, FUAFMirrorNodeDesc(), Graph);
				});
				ASSERT_THAT(IsTrue(GraphRoot->IsModifier()));
				ASSERT_THAT(IsNull(AsInjectionSite(GraphRoot)));
				const FUAFAnimNode* GraphBlend = GraphRoot->GetChildAt(0).GetReference();
				ASSERT_THAT(IsNotNull(GraphBlend));
				ASSERT_THAT(IsFalse(GraphBlend->IsModifier()));
				ASSERT_THAT(IsNull(Cast<IUAFAnimNodeBlendSpacePlayer>(GraphBlend)));

				// The authored mirror is over the blend space, so it goes over each sample and leaves
				FUAFAnimNode* AuthoredRoot = Fixture.Make([&AuthoredMirrorDesc](FUAFAnimGraphUpdateContext& Context)
				{
					FUAFNodeBundleScope NodeBundle;
					TUAFScopedTypeGuard<FUAFNodeBundleScope> NodeBundleGuard(Context, &NodeBundle);

					return AuthoredMirrorDesc.Get().CreateInstance(Context);
				});
				ASSERT_THAT(IsFalse(AuthoredRoot->IsModifier()));
				ASSERT_THAT(IsNotNull(Cast<IUAFAnimNodeBlendSpacePlayer>(AuthoredRoot)));

				Fixture.Update(*AuthoredRoot);
				ASSERT_THAT(IsTrue(AuthoredRoot->GetNumChildren() > 0));
				for (int32 ChildIndex = 0; ChildIndex < AuthoredRoot->GetNumChildren(); ++ChildIndex)
				{
					// PlayRate > Site > Mirror > Player
					const FUAFAnimNode* SampleSite = AuthoredRoot->GetChildAt(ChildIndex)->GetChildAt(0).GetReference();
					ASSERT_THAT(IsTrue(IsImplicitSite(SampleSite)));
					const FUAFAnimNode* SampleMirror = SampleSite->GetChildAt(0).GetReference();
					ASSERT_THAT(IsTrue(SampleMirror->IsModifier()));
					ASSERT_THAT(IsTrue(IsLeafPlayer(SampleMirror->GetChildAt(0).GetReference())));
				}
			});
	}

	TEST_METHOD(Scope_UntaggedNotifiesCarryTheImplicitSite)
	{
		TestCommandBuilder
			.Do(TEXT("The current and predicted notifies of a wrapped player carry its implicit site; those of a bare player carry none"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });

				FImplicitFixture Fixture;
				FUAFAnimNode* Wrapped = Fixture.Make([Sequence](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeSequencePlayer(Context, Sequence);
				});
				FUAFAnimNode* Bare = Fixture.Make([Sequence](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeBareSequencePlayer(Context, Sequence);
				});
				ASSERT_THAT(IsTrue(IsImplicitSite(Wrapped)));
				ASSERT_THAT(IsTrue(IsLeafPlayer(Bare)));

				// Ten updates of 0.1s cross the span at [0.3, 0.6].
				const FUAFNotifyEvaluationResult WrappedResult = Fixture.UpdateAndEvaluateNotifies(*Wrapped, 10, 0.1f);
				const FUAFNotifyEvaluationResult BareResult = Fixture.UpdateAndEvaluateNotifies(*Bare, 10, 0.1f);
				ASSERT_THAT(IsFalse(WrappedResult.Notifies.IsEmpty()));
				ASSERT_THAT(IsFalse(WrappedResult.PredictedNotifies.IsEmpty()));
				ASSERT_THAT(IsFalse(BareResult.Notifies.IsEmpty()));

				const void* Site = GetSiteAddress(Wrapped);
				for (const TArray<FUAFNotifyDispatchEntry>* Entries : { &WrappedResult.Notifies, &WrappedResult.PredictedNotifies })
				{
					for (const FUAFNotifyDispatchEntry& Entry : *Entries)
					{
						ASSERT_THAT(IsTrue(Entry.InjectionSite == Site));
					}
				}
				for (const TArray<FUAFNotifyDispatchEntry>* Entries : { &BareResult.Notifies, &BareResult.PredictedNotifies })
				{
					for (const FUAFNotifyDispatchEntry& Entry : *Entries)
					{
						ASSERT_THAT(IsTrue(Entry.InjectionSite == nullptr));
					}
				}
			});
	}

	TEST_METHOD(Resolve_ImplicitSiteTakesTheEmptyTagAndTheAuthoredSiteTheTaggedOne)
	{
		TestCommandBuilder
			.Do(TEXT("Under an authored site, the empty tag resolves to the player's implicit site and the authored tag skips past it"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));
				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });
				const FUAFNotifyInjectionSiteAnimNodeDesc AuthoredDesc = MakeAuthoredSiteDesc(GetUAFTestInjectionSiteTag(), Sequence);

				FImplicitFixture Fixture;
				FUAFAnimNode* AuthoredNode = Fixture.Make([&AuthoredDesc](FUAFAnimGraphUpdateContext& Context)
				{
					return AuthoredDesc.CreateInstance(Context);
				});
				const FUAFNotifyInjectionSiteAnimNode* Authored = AsInjectionSite(AuthoredNode);
				const FUAFNotifyInjectionSiteAnimNode* Implicit = AsInjectionSite(AuthoredNode->GetChildAt(0).GetReference());
				ASSERT_THAT(IsNotNull(Authored));
				ASSERT_THAT(IsNotNull(Implicit));
				ASSERT_THAT(IsTrue(Implicit->IsImplicit()));

				// The notify evaluation records the sites around each site, as dispatch then reads them.
				Fixture.UpdateAndEvaluateNotifies(*AuthoredNode, 1, 0.0f);

				ASSERT_THAT(IsTrue(Implicit->FindSiteWithTag(FGameplayTag()) == Implicit));
				ASSERT_THAT(IsTrue(Implicit->FindSiteWithTag(GetUAFTestInjectionSiteTag()) == Authored));
				ASSERT_THAT(IsTrue(Implicit->FindSiteWithTag(GetUAFTestOtherInjectionSiteTag()) == nullptr));
				ASSERT_THAT(IsTrue(Authored->FindSiteWithTag(FGameplayTag()) == nullptr));
				ASSERT_THAT(IsTrue(Authored->FindSiteWithTag(GetUAFTestInjectionSiteTag()) == Authored));
			});
	}

	TEST_METHOD(Claim_ImplicitSiteClaimsOnlyUntaggedRequestsAimedAtIt)
	{
		TestCommandBuilder
			.Do(TEXT("An implicit site claims the untagged requests aimed at it, and leaves tagged requests and untagged ones aimed elsewhere"), [&]()
			{
				using namespace UE::UAF;

				FImplicitFixture Fixture;
				FUAFAnimNode* First = Fixture.Make([](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeAnimNode<FUAFNotifyInjectionSiteAnimNode>(Context, MakeAnimNode<FUAFTestInjectionSiteBaseNode>(Context));
				});
				FUAFAnimNode* Second = Fixture.Make([](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeAnimNode<FUAFNotifyInjectionSiteAnimNode>(Context, MakeAnimNode<FUAFTestInjectionSiteBaseNode>(Context));
				});
				ASSERT_THAT(IsTrue(IsImplicitSite(First)));
				ASSERT_THAT(IsTrue(IsImplicitSite(Second)));

				TArray<FUAFNotifyModifierSpawnRequest>& PendingSpawns = Fixture.GetDispatcher().GetPendingModifierSpawns();
				ON_SCOPE_EXIT
				{
					PendingSpawns.Reset();
				};
				PendingSpawns.Add(MakeRequest(/*SpanId=*/ 1, /*Tag=*/ 1, FGameplayTag(), GetSiteAddress(First)));
				PendingSpawns.Add(MakeRequest(/*SpanId=*/ 2, /*Tag=*/ 2, FGameplayTag(), GetSiteAddress(Second)));
				PendingSpawns.Add(MakeRequest(/*SpanId=*/ 3, /*Tag=*/ 3, GetUAFTestInjectionSiteTag(), nullptr));
				PendingSpawns.Add(MakeRequest(/*SpanId=*/ 4, /*Tag=*/ 4, FGameplayTag(), nullptr));

				Fixture.Update(*First);
				ASSERT_THAT(AreEqual(NumSpawnedModifiersAt(First), 1));
				ASSERT_THAT(AreEqual(NumSpawnedModifiersAt(Second), 0));
				ASSERT_THAT(AreEqual(PendingSpawns.Num(), 3));

				Fixture.Update(*Second);
				ASSERT_THAT(AreEqual(NumSpawnedModifiersAt(Second), 1));
				ASSERT_THAT(AreEqual(PendingSpawns.Num(), 2));
				ASSERT_THAT(AreEqual(FUAFTestNotifySpawnedModifierNode::AliveCount, 2));

				// The tagged request and the untagged request aimed at no site are left for an authored site and for nobody.
				ASSERT_THAT(AreEqual(PendingSpawns[0].SpanIdentity.GetNotifyInstanceID(), 3));
				ASSERT_THAT(AreEqual(PendingSpawns[1].SpanIdentity.GetNotifyInstanceID(), 4));
			});
	}

	TEST_METHOD(Claim_AuthoredSiteNeverClaimsAnUntaggedRequest)
	{
		TestCommandBuilder
			.Do(TEXT("An authored site, with or without a tag, leaves every untagged request, aimed at it or not, and still claims by its tag"), [&]()
			{
				using namespace UE::UAF;

				FUAFNotifyInjectionSiteAnimNodeDesc UntaggedDesc;
				UntaggedDesc.Base.Build(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestInjectionSiteBaseDesc>(), {});
				FUAFNotifyInjectionSiteAnimNodeDesc TaggedDesc;
				TaggedDesc.SiteTag = GetUAFTestInjectionSiteTag();
				TaggedDesc.Base.Build(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTestInjectionSiteBaseDesc>(), {});

				FImplicitFixture Fixture;
				FUAFAnimNode* Untagged = Fixture.Make([&UntaggedDesc](FUAFAnimGraphUpdateContext& Context)
				{
					return UntaggedDesc.CreateInstance(Context);
				});
				FUAFAnimNode* Tagged = Fixture.Make([&TaggedDesc](FUAFAnimGraphUpdateContext& Context)
				{
					return TaggedDesc.CreateInstance(Context);
				});
				ASSERT_THAT(IsTrue(IsAuthoredSite(Untagged)));
				ASSERT_THAT(IsTrue(IsAuthoredSite(Tagged)));

				TArray<FUAFNotifyModifierSpawnRequest>& PendingSpawns = Fixture.GetDispatcher().GetPendingModifierSpawns();
				ON_SCOPE_EXIT
				{
					PendingSpawns.Reset();
				};
				PendingSpawns.Add(MakeRequest(/*SpanId=*/ 1, /*Tag=*/ 1, FGameplayTag(), GetSiteAddress(Untagged)));
				PendingSpawns.Add(MakeRequest(/*SpanId=*/ 2, /*Tag=*/ 2, FGameplayTag(), nullptr));
				PendingSpawns.Add(MakeRequest(/*SpanId=*/ 3, /*Tag=*/ 3, GetUAFTestInjectionSiteTag(), nullptr));

				Fixture.Update(*Untagged);
				ASSERT_THAT(AreEqual(NumSpawnedModifiersAt(Untagged), 0));
				ASSERT_THAT(AreEqual(PendingSpawns.Num(), 3));

				Fixture.Update(*Tagged);
				ASSERT_THAT(AreEqual(NumSpawnedModifiersAt(Tagged), 1));
				ASSERT_THAT(AreEqual(PendingSpawns.Num(), 2));
				ASSERT_THAT(AreEqual(PendingSpawns[0].SpanIdentity.GetNotifyInstanceID(), 1));
				ASSERT_THAT(AreEqual(PendingSpawns[1].SpanIdentity.GetNotifyInstanceID(), 2));
			});
	}

	TEST_METHOD(Metadata_NoAssetInfoMeansNoSite)
	{
		TestCommandBuilder
			.Do(TEXT("The flag alone decides: an untagged spawn state without UUAFNotifyAssetInfo gets no site, and a flag on a plain sequence gets one"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				UAnimSequence* Untagged = MakeSequence(SkeletalMesh, { FGameplayTag() });
				StripNotifyAssetInfo(*Untagged);
				ASSERT_THAT(IsFalse(Notify::NeedsImplicitInjectionSite(*Untagged)));

				UAnimSequence* Plain = MakeSequence(SkeletalMesh, {});
				UUAFNotifyAssetInfo* SaysYes = NewObject<UUAFNotifyAssetInfo>(Plain);
				SaysYes->bNeedsImplicitInjectionSite = true;
				Plain->AddMetaData(SaysYes);
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Plain)));

				FImplicitFixture Fixture;
				const FUAFAnimNode* UntaggedRoot = Fixture.Make([Untagged](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeSequencePlayer(Context, Untagged);
				});
				const FUAFAnimNode* PlainRoot = Fixture.Make([Plain](FUAFAnimGraphUpdateContext& Context)
				{
					return MakeSequencePlayer(Context, Plain);
				});
				ASSERT_THAT(IsTrue(IsLeafPlayer(UntaggedRoot)));
				ASSERT_THAT(IsTrue(IsImplicitSite(PlainRoot)));
			});
	}

	TEST_METHOD(Metadata_UpdateAddsAndRemovesTheInfo)
	{
		TestCommandBuilder
			.Do(TEXT("The writer adds one info when a sequence first needs a site, none when it does not, and removes it once every state is tagged"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				// A plain sequence, and one whose spawn states are all tagged, get no info at all.
				UAnimSequence* Plain = MakeSequence(SkeletalMesh, {});
				ASSERT_THAT(IsFalse(Notify::UpdateNotifyAssetInfo(*Plain)));
				ASSERT_THAT(AreEqual(Plain->GetMetaData().Num(), 0));
				UAnimSequence* TaggedOnly = MakeSequence(SkeletalMesh, { GetUAFTestInjectionSiteTag() });
				ASSERT_THAT(AreEqual(TaggedOnly->GetMetaData().Num(), 0));

				// Building an untagged one wrote the info; writing again keeps that one object.
				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });
				const UUAFNotifyAssetInfo* AssetInfo = Sequence->FindMetaDataByClass<UUAFNotifyAssetInfo>();
				ASSERT_THAT(IsNotNull(AssetInfo));
				ASSERT_THAT(IsTrue(AssetInfo->bNeedsImplicitInjectionSite));
				ASSERT_THAT(IsTrue(Notify::UpdateNotifyAssetInfo(*Sequence)));
				ASSERT_THAT(AreEqual(Sequence->GetMetaData().Num(), 1));

				// Once the state is tagged the info is removed, so the asset carries nothing it does not need.
				UUAFTestSpawnModifierNotifyState* NotifyState = CastChecked<UUAFTestSpawnModifierNotifyState>(Sequence->Notifies[0].NotifyStateClass);
				NotifyState->SiteTag = GetUAFTestInjectionSiteTag();
				ASSERT_THAT(IsFalse(Notify::UpdateNotifyAssetInfo(*Sequence)));
				ASSERT_THAT(AreEqual(Sequence->GetMetaData().Num(), 0));
				ASSERT_THAT(IsFalse(Notify::NeedsImplicitInjectionSite(*Sequence)));

				// And added again when a state loses its tag.
				NotifyState->SiteTag = FGameplayTag();
				ASSERT_THAT(IsTrue(Notify::UpdateNotifyAssetInfo(*Sequence)));
				ASSERT_THAT(AreEqual(Sequence->GetMetaData().Num(), 1));
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Sequence)));
			});
	}

	TEST_METHOD(Metadata_CompositeReadsSegmentFlags)
	{
		TestCommandBuilder
			.Do(TEXT("A composite needs a site when its own flag or a segment's flag is set; the writer scans only the composite's own notifies"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				UAnimSequence* Segment = MakeSequence(SkeletalMesh, { FGameplayTag() });
				UAnimComposite* Composite = MakeComposite(SkeletalMesh, Segment);
				ASSERT_THAT(IsNull(Composite->FindMetaDataByClass<UUAFNotifyAssetInfo>()));
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Composite)));

				// A composite that plays that composite reads through it.
				UAnimComposite* Outer = MakeComposite(SkeletalMesh, Composite);
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Outer)));

				// The segment's flag is what the composite reads; the composite's own notifies are empty, so its writer records nothing.
				StripNotifyAssetInfo(*Segment);
				ASSERT_THAT(IsFalse(Notify::NeedsImplicitInjectionSite(*Composite)));
				ASSERT_THAT(IsFalse(Notify::NeedsImplicitInjectionSite(*Outer)));
				ASSERT_THAT(IsFalse(Notify::UpdateNotifyAssetInfo(*Composite)));
				ASSERT_THAT(IsNull(Composite->FindMetaDataByClass<UUAFNotifyAssetInfo>()));

				// A flag on the composite itself counts as well.
				UUAFNotifyAssetInfo* Own = NewObject<UUAFNotifyAssetInfo>(Composite);
				Own->bNeedsImplicitInjectionSite = true;
				Composite->AddMetaData(Own);
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Composite)));
			});
	}

	TEST_METHOD(Metadata_MontageReadsTheSequencesItPlays)
	{
		TestCommandBuilder
			.Do(TEXT("A montage needs a site when a sequence it plays carries the flag, and is never flagged for the notifies on its own tracks"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				UAnimSequence* Flagged = MakeSequence(SkeletalMesh, { FGameplayTag() });
				UAnimSequence* Plain = MakeSequence(SkeletalMesh, {});
				UAnimMontage* WithSpawn = UAnimMontage::CreateSlotAnimationAsDynamicMontage(Flagged, FAnimSlotGroup::DefaultSlotName, 0.0f, 0.0f);
				UAnimMontage* WithoutSpawn = UAnimMontage::CreateSlotAnimationAsDynamicMontage(Plain, FAnimSlotGroup::DefaultSlotName, 0.0f, 0.0f);
				ASSERT_THAT(IsNotNull(WithSpawn));
				ASSERT_THAT(IsNotNull(WithoutSpawn));

				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*WithSpawn)));
				ASSERT_THAT(IsFalse(Notify::NeedsImplicitInjectionSite(*WithoutSpawn)));

				// The writer never flags the montage itself.
				ASSERT_THAT(IsFalse(Notify::UpdateNotifyAssetInfo(*WithSpawn)));
				ASSERT_THAT(IsNull(WithSpawn->FindMetaDataByClass<UUAFNotifyAssetInfo>()));
			});
	}

	TEST_METHOD(Metadata_NonSequenceAssetIsFalse)
	{
		TestCommandBuilder
			.Do(TEXT("An animation asset that is not a sequence base never needs a site, and the wrap helper leaves its node alone"), [&]()
			{
				using namespace UE::UAF;

				UBlendSpace* BlendSpace = NewObject<UBlendSpace>(GetTransientPackage(), NAME_None, RF_Transient);
				ASSERT_THAT(IsFalse(Notify::NeedsImplicitInjectionSite(*BlendSpace)));

				FImplicitFixture Fixture;
				const FUAFAnimNode* Root = Fixture.Make([BlendSpace](FUAFAnimGraphUpdateContext& Context)
				{
					FUAFAnimNodePtr Node = MakeAnimNode<FUAFNullPoseNode>(Context);
					Notify::TryWrapWithImplicitInjectionSite(Context, Node, BlendSpace);
					return Node;
				});
				ASSERT_THAT(IsNull(AsInjectionSite(Root)));
			});
	}

	TEST_METHOD(EditorSync_PlacementRecordsTheAssetInfo)
	{
		TestCommandBuilder
			.Do(TEXT("Placing an untagged spawn state flags its sequence through the state's placement hook, with no save"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });
				StripNotifyAssetInfo(*Sequence);
				ASSERT_THAT(IsFalse(Notify::NeedsImplicitInjectionSite(*Sequence)));

				UUAFTestSpawnModifierNotifyState* NotifyState = CastChecked<UUAFTestSpawnModifierNotifyState>(Sequence->Notifies[0].NotifyStateClass);
				NotifyState->OnAnimNotifyCreatedInEditor(Sequence->Notifies[0]);
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Sequence)));
			});
	}

	TEST_METHOD(EditorSync_ScriptedAddRecordsTheAssetInfo)
	{
		TestCommandBuilder
			.Do(TEXT("A spawn state added through UAnimationBlueprintLibrary, as a script does, flags its sequence through the placement hook"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, {});
				ASSERT_THAT(IsNull(Sequence->FindMetaDataByClass<UUAFNotifyAssetInfo>()));

				const FName TrackName(TEXT("UAFScriptedTrack"));
				ASSERT_THAT(IsTrue(CallAnimationLibrary(TEXT("AddAnimationNotifyTrack"), [&](UFunction& Function, void* Params)
				{
					SetLibraryObjectParam(Function, Params, TEXT("AnimationSequenceBase"), Sequence);
					SetLibraryParam<FNameProperty>(Function, Params, TEXT("NotifyTrackName"), TrackName);
				})));

				UObject* Added = nullptr;
				ASSERT_THAT(IsTrue(CallAnimationLibrary(TEXT("AddAnimationNotifyStateEvent"), [&](UFunction& Function, void* Params)
				{
					SetLibraryObjectParam(Function, Params, TEXT("AnimationSequenceBase"), Sequence);
					SetLibraryParam<FNameProperty>(Function, Params, TEXT("NotifyTrackName"), TrackName);
					SetLibraryParam<FFloatProperty>(Function, Params, TEXT("StartTime"), 0.3f);
					SetLibraryParam<FFloatProperty>(Function, Params, TEXT("Duration"), 0.3f);
					SetLibraryObjectParam(Function, Params, TEXT("NotifyStateClass"), UUAFTestSpawnModifierNotifyState::StaticClass());
				}, &Added)));
				ASSERT_THAT(IsNotNull(Cast<UUAFTestSpawnModifierNotifyState>(Added)));
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Sequence)));
			});
	}

	TEST_METHOD(EditorSync_NotifyRemovalRecords)
	{
		TestCommandBuilder
			.Do(TEXT("Removing the last untagged spawn state clears the flag: a placed state listens to the notify changes of its sequence"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });
				UUAFTestSpawnModifierNotifyState* NotifyState = CastChecked<UUAFTestSpawnModifierNotifyState>(Sequence->Notifies[0].NotifyStateClass);
				NotifyState->OnAnimNotifyCreatedInEditor(Sequence->Notifies[0]);
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Sequence)));

				// What the notify panel and the scripting library do after they remove a notify
				Sequence->Notifies.Reset();
				Sequence->RefreshCacheData();
				ASSERT_THAT(IsFalse(Notify::NeedsImplicitInjectionSite(*Sequence)));
			});
	}

	TEST_METHOD(EditorSync_TagEditRecords)
	{
		TestCommandBuilder
			.Do(TEXT("Editing SiteTag on a spawn state, as the details panel does, rewrites the flag of the state's sequence"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Sequence)));
				UUAFTestSpawnModifierNotifyState* NotifyState = CastChecked<UUAFTestSpawnModifierNotifyState>(Sequence->Notifies[0].NotifyStateClass);
				const FName SiteTagName = GET_MEMBER_NAME_CHECKED(UUAFSpawnModifierNotifyState, SiteTag);
				FPropertyChangedEvent TagChanged(UUAFSpawnModifierNotifyState::StaticClass()->FindPropertyByName(SiteTagName));

				NotifyState->SiteTag = GetUAFTestInjectionSiteTag();
				NotifyState->PostEditChangeProperty(TagChanged);
				ASSERT_THAT(IsFalse(Notify::NeedsImplicitInjectionSite(*Sequence)));

				NotifyState->SiteTag = FGameplayTag();
				NotifyState->PostEditChangeProperty(TagChanged);
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Sequence)));
			});
	}

	TEST_METHOD(EditorSync_UndoRecords)
	{
		TestCommandBuilder
			.Do(TEXT("An undo that restores a spawn state rewrites the flag of its sequence"), [&]()
			{
				using namespace UE::UAF;
				using namespace UE::UAF::Tests::NotifyHandler::Pipeline;

				USkeletalMesh* SkeletalMesh = LoadEngineSkeletalCube();
				ASSERT_THAT(IsNotNull(SkeletalMesh));

				UAnimSequence* Sequence = MakeSequence(SkeletalMesh, { FGameplayTag() });
				StripNotifyAssetInfo(*Sequence);
				Sequence->Notifies[0].NotifyStateClass->PostEditUndo();
				ASSERT_THAT(IsTrue(Notify::NeedsImplicitInjectionSite(*Sequence)));
			});
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
