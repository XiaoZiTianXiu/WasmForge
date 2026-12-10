// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"

#include "MetaHumanAnimatorScriptingExportTypes.h"
#include "MetaHumanAnimatorScriptingIdentityTypes.h"
#include "MetaHumanAnimatorScriptingPerformanceTypes.h"
#include "MetaHumanAnimatorScriptingTypes.h"

#include "MetaHumanAnimatorScriptingSubsystem.generated.h"

#define UE_API METAHUMANANIMATORSCRIPTING_API

class UAnimSequence;
class UMetaHumanIdentityFrameAsyncResult;
class UMetaHumanIdentityMutationAsyncResult;
class UMetaHumanIdentityPreparationAsyncResult;
class UMetaHumanIdentityRigAsyncResult;
class UMetaHumanPerformanceProcessingAsyncResult;
class UFootageCaptureData;
class USoundWave;
class UMetaHumanIdentity;
class UMetaHumanPerformance;

/**
 * Edits and inspects MetaHuman Animator assets: MetaHuman Identities, which fit a MetaHuman face to footage or a mesh,
 * and MetaHuman Performances, which solve facial (and body) animation from footage or audio with an Identity, and
 * export it.
 *
 * Identity markers are addressed by pose, the index of a promoted frame in that pose, and the curve's name.
 * Performance frames are animation frame indices, as UMetaHumanPerformance::GetAnimationData counts them: 0 is the
 * first frame of the Performance's animation.
 *
 * Building an Identity is a pipeline, and each Identity pipeline function is one stage of it: create the Identity from
 * footage or a mesh, promote and track at least one neutral frame, conform the face, generate the rig, then prepare it for
 * MetaHuman Performance. Teeth fitting is optional and runs automatically during rig generation. Preparing for
 * performance must come last: it trains solvers against the rig's current DNA, and both GenerateIdentityRig and
 * FitIdentityTeeth rewrite that DNA, which discards the solvers. Every successful Identity mutation returns a
 * GateLedger recomputed from the asset; each unsatisfied gate names its first unmet precondition and the function
 * that clears it, so an Identity part-built by another session or the editor can be resumed.
 *
 * Every change is one undo step unless its function says otherwise. Assets are not saved, except where a function
 * says so. The Identity and Performance pipeline functions return a result that completes with their value, or
 * with a single classified "[Label] condition recovery" error. The other functions raise, with a message starting
 * with "[Code:Argument]".
 *
 * Every function is both PythonCallable and an MCP tool (AICallable), registered with the toolset registry when it is loaded.
 */
UCLASS(MinimalAPI)
class UMetaHumanAnimatorScriptingSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:

	// UEditorSubsystem
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;

	// IToolsetProvider
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;

	// Identity

	/**
	 * Create a MetaHuman Identity from footage by creating a new Identity asset with its Face component and Neutral pose.
	 * The returned Identity reference feeds the next pipeline verb. WORKFLOW: the entry point for footage-sourced
	 * identities. An existing asset is never overwritten.
	 * @param CaptureData REQUIRED. The footage containing the source imagery. A null, invalid, or unverifiable asset is rejected.
	 * @param bAddTeethPose Default false. If true, also create a Teeth pose. Request it only when the footage contains usable teeth imagery; TeethReady remains an explicitly reported gate either way.
	 * @param OutputLocation Optional. Pass {} for defaults. See FMetaHumanAnimatorOutputLocation.
	 * @return An async result whose Value carries the created Identity for the next verb.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API UMetaHumanIdentityMutationAsyncResult* CreateIdentityFromFootage(UFootageCaptureData* CaptureData, bool bAddTeethPose = false, FMetaHumanAnimatorOutputLocation OutputLocation = FMetaHumanAnimatorOutputLocation());

	/**
	 * Create a MetaHuman Identity from a Static or Skeletal Mesh of a head (Mesh to MetaHuman): a new Identity asset
	 * with its Face component and a Neutral pose, plus the Mesh Capture Data asset the pose uses, as the editor's
	 * Create Components From Mesh does. An existing Mesh Capture Data can be passed instead, and is then used as it is,
	 * so several Identities can share one. WORKFLOW: the entry point for mesh-sourced identities; continue with
	 * PromoteAndTrackCameraFrame. An existing asset is never overwritten.
	 * @param Mesh REQUIRED. The Static or Skeletal Mesh to build the Identity from, or a Mesh Capture Data whose Target Mesh is one.
	 * @param OutputLocation Optional. Pass {} for defaults. See FMetaHumanAnimatorOutputLocation. For a mesh, a Mesh Capture Data is created in the same folder, named after the mesh with a _CaptureData suffix; a Mesh Capture Data passed in creates no new asset.
	 * @return An async result whose Value carries the created Identity for the next verb.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API UMetaHumanIdentityMutationAsyncResult* CreateIdentityFromMesh(UObject* Mesh, FMetaHumanAnimatorOutputLocation OutputLocation = FMetaHumanAnimatorOutputLocation());

	/**
	 * Add a Teeth pose to an existing MetaHuman Identity, enabling teeth frame tracking and teeth fitting.
	 *
	 * WORKFLOW: Call when an identity was created without a teeth pose but teeth fitting is now required.
	 * Promote and track teeth frames, then call FitIdentityTeeth before preparing for performance.
	 *
	 * The teeth pose inherits its source footage and camera view from the identity's Neutral pose. When the
	 * Neutral camera is empty, the footage's first camera view is used.
	 *
	 * An identity can hold at most one Teeth pose; duplicate calls fail with [InvalidState:TeethPoseAlreadyExists].
	 *
	 * @param Identity REQUIRED. The identity to add the teeth pose to. Must have an existing Face component.
	 * @return An async result whose Value carries the updated Identity and post-mutation GateLedger, or a classified error. An already-open Identity editor does not show the new pose until it is reopened.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API UMetaHumanIdentityMutationAsyncResult* AddIdentityTeethPose(UMetaHumanIdentity* Identity);

	/**
	 * Promote one footage frame on an existing MetaHuman Identity and track its facial contours so the frame can contribute
	 * to the face solve. The promoted frame will be used to solve. WORKFLOW: call this after creating the identity from footage and before conforming the face. The
	 * neutral pose needs at least one tracked frame before it can be solved, and exactly one promoted frame should be
	 * marked as the front view: promoting a frame as the front view clears the flag on the pose's other frames, as the editor's
	 * Front View toggle does. Read the returned GateLedger to decide whether to promote more frames or move on to the
	 * solve. If the requested frame is already promoted on the specified pose, the call is rejected with
	 * [InvalidState:FrameAlreadyPromoted] to prevent creating duplicate frames. Tracking runs automatically within this call,
	 * so do not call it a second time on the same frame.
	 *
	 * Tracking runs on the calling thread, so the editor is unresponsive until the call returns.
	 * @param Identity REQUIRED. The identity to promote the frame on. It must already have a Face component and a footage-backed pose.
	 * @param PoseType REQUIRED. The pose the frame belongs to. Use Neutral for the primary face solve; Teeth is valid only when the identity has a teeth pose. Invalid and Custom are rejected.
	 * @param FrameNumber REQUIRED. The source footage frame number to promote. The user supplies it; do not guess. An out-of-range, depth-less, or excluded frame is rejected with a named error.
	 * @param bIsFrontView REQUIRED. True when this frame is the frontal view. Frontal ordering affects solve quality, so a wrong choice yields a poor solve rather than an error. Ask the user when it is not stated.
	 * @param Options Optional. Pass {} for defaults. See FMetaHumanIdentityFrameTrackingOptions for every field and its default; never substitute 0 for an omitted numeric field.
	 * @return An async result whose Value reports the promoted frame index, whether valid contour data was produced, and the reason for each optional output. Value.Base.Warning reports a depth diagnostics issue with the frame, such as poor depth coverage or a missing depth calibration. Rejected preconditions leave the identity unchanged.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API UMetaHumanIdentityFrameAsyncResult* PromoteAndTrackFrame(UMetaHumanIdentity* Identity, EIdentityPoseType PoseType, int32 FrameNumber, bool bIsFrontView, FMetaHumanIdentityFrameTrackingOptions Options = FMetaHumanIdentityFrameTrackingOptions());

	/**
	 * Promote a camera frame on a mesh-based MetaHuman Identity and track its facial contours, as promoting a view and
	 * Track Current do in the editor: the mesh is rendered from the camera at 2048x2048 pixels and the face's markers
	 * are tracked on that image. WORKFLOW: call this after CreateIdentityFromMesh and before conforming the face. The
	 * neutral pose needs at least one tracked frame, and one frame marked as the front view: promoting a frame as the
	 * front view clears the flag on the pose's other frames. Pass {} as View for the automatic front view, which suits a
	 * MetaHuman-oriented head mesh; the result reports the view used. A pose can hold several camera frames.
	 *
	 * Rendering needs a renderer, so the call fails under -nullrhi. Rendering and tracking run on the calling thread,
	 * so the editor is unresponsive until the call returns.
	 * @param Identity REQUIRED. The identity to promote the frame on. It must have a Face component and a mesh-based pose.
	 * @param PoseType REQUIRED. The pose the frame belongs to. Use Neutral for the primary face solve; Teeth is valid only when the identity has a mesh-based teeth pose. Invalid and Custom are rejected.
	 * @param bIsFrontView REQUIRED. True when this frame is the frontal view. The automatic view is a front view.
	 * @param View Optional. Pass {} for the automatic front view. See FMetaHumanIdentityCameraView for every field and its default.
	 * @param Options Optional. Pass {} for defaults. See FMetaHumanIdentityFrameTrackingOptions; the overlay is drawn on the rendered frame.
	 * @return An async result whose Value reports the promoted frame index, the camera view used, whether valid contour data was produced, and the reason for each optional output. Rejected preconditions leave the identity unchanged.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API UMetaHumanIdentityFrameAsyncResult* PromoteAndTrackCameraFrame(UMetaHumanIdentity* Identity, EIdentityPoseType PoseType, bool bIsFrontView, FMetaHumanIdentityCameraView View = FMetaHumanIdentityCameraView(), FMetaHumanIdentityFrameTrackingOptions Options = FMetaHumanIdentityFrameTrackingOptions());

	/**
	 * Solve the MetaHuman Identity's face by fitting the template mesh to the tracked neutral frames.
	 *
	 * The solve runs on the calling thread and takes tens of seconds, during which the editor is unresponsive.
	 *
	 * @param Identity REQUIRED. The identity to solve. Its Face component must pass the engine's CanConform() prerequisites including its neutral pose 
	 * must already have a promoted frame with valid tracked contour data, otherwise the call is rejected with [InvalidState:NotReadyToConform].
	 * @return An async result whose Value sets Warning when the solve succeeded but reported a non-fatal condition.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API UMetaHumanIdentityMutationAsyncResult* ConformIdentityFace(UMetaHumanIdentity* Identity);

	/**
	 * Generate the facial rig for a conformed MetaHuman Identity using the AutoRig cloud service.
	 *
	 * This verb consumes an external cloud service and its quota, under the user's MetaHuman service account; the caller
	 * cannot sign in on the user's behalf. It is the only identity verb whose work happens off this machine, so it can
	 * take minutes and can fail for reasons unrelated to the asset.
	 *
	 * When the identity has a teeth pose with valid tracked data, teeth are fitted automatically once the rig arrives,
	 * matching what the MetaHuman Identity editor does. FitIdentityTeeth is therefore normally unnecessary after this call.
	 *
	 * @param Identity REQUIRED. The identity to rig. Its face must already be conformed, otherwise the call is rejected
	 * with [InvalidState:NotConformed].
	 * @return An async result whose Value carries the rigged identity and the recomputed GateLedger. Cancel() stops waiting with
	 *         [Canceled]; the service request itself cannot be stopped, so a rig that still arrives is applied.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API UMetaHumanIdentityRigAsyncResult* GenerateIdentityRig(UMetaHumanIdentity* Identity);

	/**
	 * Fit the teeth of a rigged MetaHuman Identity to produce its final DNA. WORKFLOW: this normally runs automatically as
	 * part of GenerateIdentityRig, so call it only to re-fit after changing the teeth pose or its tracked frames, or when
	 * the rig was generated without a teeth pose that was added afterwards. Calling it again is safe and simply recomputes
	 * the final DNA.
	 *
	 * This rewrites the identity's DNA, which discards any predictive solvers already trained against the previous DNA. If
	 * the identity was already prepared for performance, this undoes that and PrepareIdentityForPerformance must be run
	 * again; the returned GateLedger will show PerformanceReady no longer satisfied.
	 *
	 * @param Identity REQUIRED. The identity whose teeth should be fitted. It must already have a generated rig and a teeth
	 * pose with a tracked frame, otherwise the call is rejected with [InvalidState:CannotFitTeeth], naming the missing precondition and the call that adds it.
	 * @return An async result whose Value sets Warning when the fit succeeded but reported a non-fatal condition.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API UMetaHumanIdentityMutationAsyncResult* FitIdentityTeeth(UMetaHumanIdentity* Identity);

	/**
	 * Train the predictive solvers a rigged MetaHuman Identity needs before it can drive a MetaHuman Performance. WORKFLOW:
	 * this is the last stage. Run it after the rig and after any teeth fitting, both of which discard trained solvers.
	 *
	 * Training runs locally in the background and can take several minutes. The editor remains usable and shows a
	 * progress notification with a Cancel button. Success is returned only after training finishes and its results are
	 * applied. GetProgress() reports the training and Cancel() stops it; cancellation returns [Canceled] without applying
	 * the trained results.
	 *
	 * @param Identity REQUIRED. The identity to prepare. It must already have a generated rig, otherwise the call is
	 * rejected with [InvalidState:NotAutoRigged].
	 * @return An async result whose Value carries the identity and the recomputed gate ledger.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API UMetaHumanIdentityPreparationAsyncResult* PrepareIdentityForPerformance(UMetaHumanIdentity* Identity);

	/**
	 * Report where an existing MetaHuman Identity stands in the pipeline without changing it. WORKFLOW: call this when
	 * resuming an identity this session did not build, to find the next verb. Do not call it after a mutation, because
	 * that call already returned the same ledger.
	 *
	 * This is the only verb here that returns its payload directly rather than through an async result, because it only
	 * reads flags and counts already in memory. It decodes no footage and touches no cloud service.
	 *
	 * @param Identity REQUIRED. The identity to inspect. It is not modified. A null or pending-destruction asset is rejected with [InvalidParams:Identity].
	 * @return The gate ledger, what the face was built from, and a per-pose promoted and tracked frame count. Failure is raised on the call itself, never as a field of this payload.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MetaHuman Animator|Identity")
	UE_API FMetaHumanIdentityInspectionResult InspectIdentity(UMetaHumanIdentity* Identity);

	/**
	 * Removes a part from the Identity, as Delete in the editor's parts tree does. Close the Identity's editor first.
	 * @param Part The part to remove; the Identity must have it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API void RemovePart(UMetaHumanIdentity* Identity, EMetaHumanAnimatorIdentityPart Part);

	/**
	 * Resets the Face's template mesh to the MetaHuman template, undoing the conforming (solve), as the editor's Reset
	 * Template Mesh does. The Face is no longer conformed. Cannot be undone.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API void ResetTemplateMesh(UMetaHumanIdentity* Identity);

	/**
	 * The marker curves and key points of a promoted frame, sorted by name: which are active and visible, and their
	 * control points.
	 * @param Pose The Face's pose the frame belongs to.
	 * @param FrameIndex Index of the promoted frame in the pose, from 0 in the order the editor lists them.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MetaHuman Animator|Identity")
	UE_API TArray<FMetaHumanIdentityMarkerCurve> GetMarkerCurves(UMetaHumanIdentity* Identity, EIdentityPoseType Pose, int32 FrameIndex);

	/**
	 * Sets whether a marker curve is active (used for conforming) and visible, as the markers outliner's check boxes
	 * do. The curve's start and end key points follow: each is active or visible when any curve using it is. The state of a key
	 * point that curves start or end at cannot be set, since it follows those curves.
	 * @param CurveName A Name from GetMarkerCurves.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API void SetMarkerCurveState(UMetaHumanIdentity* Identity, EIdentityPoseType Pose, int32 FrameIndex, const FString& CurveName, bool bActive, bool bVisible);

	/**
	 * Moves a marker curve's control points, as dragging them in the editor does: the curve is marked as edited by
	 * hand and its shape, and that of the curves sharing a moved key point, follows the new points.
	 * @param CurveName A Name from GetMarkerCurves.
	 * @param Positions The new positions in image pixels, one per control point GetMarkerCurves lists, in its order.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Identity")
	UE_API void SetMarkerCurvePoints(UMetaHumanIdentity* Identity, EIdentityPoseType Pose, int32 FrameIndex, const FString& CurveName, const TArray<FVector2D>& Positions);

	// Performance

	/**
	 * Inspect the supplied footage without creating or changing a Performance asset, loading
	 * solve models, or starting processing. Returns observed source facts and capability
	 * availability only; does not return recommendations, rankings, alternatives, or prose
	 * advice. A null or invalid Footage returns [InvalidInput] in the inspection result.
	 * Use this call when you need the actual view indices, source facts, or available solve
	 * capabilities before GenerateAnimationFromFootage; it is informative and is not a required
	 * lifecycle step.
	 *
	 * @param Footage REQUIRED. The supplied UFootageCaptureData asset to inspect.
	 * @return A synchronous FMetaHumanPerformanceFootageInspection containing one facts entry
	 *         per actual view in source order, typed source facts where available, capability
	 *         flags, and a classified error with ErrorCode, ErrorMessage, and NextAction only
	 *         when inspection fails.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MetaHuman Animator|Performance")
	UE_API FMetaHumanPerformanceFootageInspection InspectFootageForPerformance(UFootageCaptureData* Footage);

	/**
	 * Create, configure, and process a UMetaHumanPerformance from the supplied footage. Solved animation stays
	 * in the Performance; no UAnimSequence is created.
	 * After the result completes without an error, check Value.AnimationDataStatus and Value.Diagnostics.
	 * Produced means solved data exists, not that every requested channel succeeded or a sequence exists.
	 * Report PartiallyProduced as partial, with its quality warnings. If a sequence is the approved deliverable,
	 * export suitable data with ExportPerformanceAnimationSequence, which validates readiness; never after an error
	 * or NoValidAnimationData.
	 * WORKFLOW: call InspectFootageForPerformance(Footage) first, unless the user already gave
	 * you everything you need. Select InputType from those facts:
	 *   DepthSequenceCount >= 1 && bDepthSolveAvailable -> DepthFootage. Params.Identity REQUIRED; Params.CameraIndex as for MonoFootage.
	 *   Views not empty                                -> MonoFootage. Params.CameraIndex = a
	 *                                                      selected Views[].Index. Face and body
	 *                                                      solving both run WITHOUT an Identity;
	 *                                                      a supplied Identity is ignored.
	 *   bHasAudio, no usable views                     -> Audio.
	 * Copy the inspection's exact FrameRange into Params.ProcessingFrameRange. Set Params.InputType only
	 * when the user explicitly chooses a mode; the model must select a concrete InputType from
	 * InspectFootageForPerformance before calling, and explicit input requests are never silently
	 * changed. If inspection facts require user input, ask the user before calling.
	 * On success, Value.PerformanceAssetPath contains the created asset path.
	 * Not blindly retry-safe after success: reuse the created Performance asset rather than re-running;
	 * retry failures only when recovery guidance indicates it is safe.
	 *
	 * @param Footage REQUIRED. Valid loaded UFootageCaptureData asset to process.
	 * @param Params REQUIRED. See FMetaHumanPerformanceParams.
	 * @param OutputLocation Optional. Pass {} for defaults. See FMetaHumanAnimatorOutputLocation.
	 * @return UMetaHumanPerformanceProcessingAsyncResult resolving to FMetaHumanPerformanceGenerationResult;
	 *         GetProgress() reports the processing and Cancel() stops it. A failure, including a pipeline that failed
	 *         or was canceled, completes it with a classified "[Label] detail next-action" error instead; see
	 *         EMetaHumanPerformanceErrorCode.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Performance")
	UE_API UMetaHumanPerformanceProcessingAsyncResult* GenerateAnimationFromFootage(UFootageCaptureData* Footage, FMetaHumanPerformanceParams Params, FMetaHumanAnimatorOutputLocation OutputLocation = FMetaHumanAnimatorOutputLocation());

	/**
	 * Create, configure, and process a UMetaHumanPerformance from the supplied sound wave with the offline audio
	 * solver. Solved animation stays in the Performance; no UAnimSequence is created.
	 * After the result completes without an error, check Value.AnimationDataStatus and Value.Diagnostics.
	 * Produced means solved data exists, not that every requested channel succeeded or a sequence exists.
	 * Report PartiallyProduced as partial, with its quality warnings. If a sequence is the approved deliverable,
	 * export suitable data with ExportPerformanceAnimationSequence, which validates readiness; never after an error
	 * or NoValidAnimationData.
	 * WORKFLOW: Pass the sound wave asset directly. On success, Value.PerformanceAssetPath
	 * contains the created asset path.
	 * Not blindly retry-safe after success: reuse the created Performance asset rather than re-running;
	 * retry failures only when recovery guidance indicates it is safe.
	 *
	 * @param Audio REQUIRED. Valid loaded USoundWave asset to process into facial animation.
	 * @param Params Optional. Pass {} for defaults. See FMetaHumanPerformanceAudioParams.
	 * @param OutputLocation Optional. Pass {} for defaults. See FMetaHumanAnimatorOutputLocation.
	 * @return UMetaHumanPerformanceProcessingAsyncResult resolving to FMetaHumanPerformanceGenerationResult;
	 *         GetProgress() reports the processing and Cancel() stops it. A failure, including a pipeline that failed
	 *         or was canceled, completes it with a classified "[Label] detail next-action" error instead; see
	 *         EMetaHumanPerformanceErrorCode.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Performance")
	UE_API UMetaHumanPerformanceProcessingAsyncResult* GenerateAnimationFromAudio(USoundWave* Audio, FMetaHumanPerformanceAudioParams Params = FMetaHumanPerformanceAudioParams(), FMetaHumanAnimatorOutputLocation OutputLocation = FMetaHumanAnimatorOutputLocation());

	/**
	 * Process the supplied existing UMetaHumanPerformance asset in place. Supports both footage-backed and
	 * audio-backed Performance assets. The asset's current configuration is the baseline; Params only changes
	 * explicitly selected values. Pass {} to process it as currently configured. InputType Unknown, Identity nullptr,
	 * CameraIndex INDEX_NONE, an omitted processing range, and empty option lists all preserve the asset's existing
	 * configuration. When processing an Audio-input Performance, FootageCaptureData is not required if the asset has
	 * valid Audio configured.
	 * Returns the processing result for the same asset; creates no new Performance and no UAnimSequence.
	 * After the result completes without an error, check Value.AnimationDataStatus and Value.Diagnostics.
	 * Produced means solved data exists, not that every requested channel succeeded or a sequence exists.
	 * Report PartiallyProduced as partial, with its quality warnings. If a sequence is the approved deliverable,
	 * export suitable data with ExportPerformanceAnimationSequence, which validates readiness; never after an error
	 * or NoValidAnimationData.
	 *
	 * @param Performance REQUIRED. The existing UMetaHumanPerformance asset to configure and process. It may be newly
	 *                    authored and never previously processed. It must have valid source data configured (either
	 *                    FootageCaptureData for footage solves, or Audio for audio solves).
	 * @param Params Optional. Explicit fields replace the corresponding asset configuration; omitted values preserve it.
	 *               Conflicting EnableOptions and DisableOptions return [InvalidParams:SolveOptions].
	 * @return A UMetaHumanPerformanceProcessingAsyncResult whose Value references the same Performance asset;
	 *         GetProgress() reports the processing and Cancel() stops it. A failure, including a pipeline that failed
	 *         or was canceled, completes it with a classified "[Label] detail next-action" error instead; see
	 *         EMetaHumanPerformanceErrorCode.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Performance")
	UE_API UMetaHumanPerformanceProcessingAsyncResult* ProcessPerformance(
		UMetaHumanPerformance* Performance,
		FMetaHumanPerformanceParams Params = FMetaHumanPerformanceParams());

	/**
	 * Creates and saves a new standalone UAnimSequence from a processed Performance. Use it when a sequence is the
	 * requested deliverable, after processing reached terminal completion and Value.AnimationDataStatus and
	 * Value.Diagnostics were checked; never after an error or NoValidAnimationData. PartiallyProduced data may be
	 * exported if it suits the approved deliverable; report it as partial.
	 * Face curves export by default; set Options.bExportFace false with Options.bExportBody true for body-only; at
	 * least one must be on. With no target, face-only binds Face_Archetype_Skeleton (no rig needed); body needs
	 * processed body data, defaults to the performer skeleton, and a supplied body target must be a Skeletal Mesh.
	 * Saved before return; Result.AnimationSequencePath names it. Requested face or body content never silently
	 * degrades.
	 *
	 * @param Performance REQUIRED. The processed MetaHuman Performance to bake. Must be a valid, loaded asset.
	 * @param Options Destination, content, and optional target-skeleton options. Pass {} for the
	 *                editor-equivalent default export (face curves on); see FMetaHumanPerformanceAnimationExportOptions
	 *                for per-field defaults. Never substitute 0 for an omitted field.
	 * @return The complete outcome; see FMetaHumanPerformanceAnimationExportResult for result fields. ErrorCode is one of:
	 *         InvalidPerformance, NothingToExport, NoProcessedFrames, NoBodyData, BodyTrackerUnavailable,
	 *         InvalidOutputPath, AssetExists, MissingTargetSkeleton, InvalidTargetSkeleton, MissingBodyRetargeter,
	 *         ExportFailed, or SaveFailed. NextAction carries the recovery instruction; SaveFailed leaves the
	 *         destination empty.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman Animator|Performance")
	UE_API FMetaHumanPerformanceAnimationExportResult ExportPerformanceAnimationSequence(UMetaHumanPerformance* Performance, FMetaHumanPerformanceAnimationExportOptions Options = FMetaHumanPerformanceAnimationExportOptions());

	/**
	 * Whether a Performance can be processed now and, if not, why: the first unmet requirement, as the Performance
	 * editor's Process button tooltip says it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MetaHuman Animator|Performance")
	UE_API FMetaHumanPerformanceProcessingReadiness GetProcessingReadiness(UMetaHumanPerformance* Performance);

	/**
	 * The solved head pose of each frame in [StartFrame, EndFrame).
	 * @param StartFrame First frame, from 0.
	 * @param EndFrame Frame after the last one; -1 for the end of the animation. Ask for the range you need: a take has
	 *        one entry per frame.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MetaHuman Animator|Performance")
	UE_API TArray<FMetaHumanPerformanceHeadPose> GetHeadPoses(UMetaHumanPerformance* Performance, int32 StartFrame, int32 EndFrame);

	/** What the Performance can export now: animation, head movement and the Level Sequence tracks. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MetaHuman Animator|Performance")
	UE_API FMetaHumanPerformanceExportCapabilities GetExportCapabilities(UMetaHumanPerformance* Performance);

	/** The names of the face animation curves the Performance solved, sorted. Empty when it has no face animation. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MetaHuman Animator|Performance")
	UE_API TArray<FString> GetAnimationCurveNames(UMetaHumanPerformance* Performance);

	/**
	 * The face animation curves of the Performance that a target skeleton lacks, sorted: an Animation Sequence export to
	 * that skeleton drops them. Empty when the skeleton has them all, or the Performance has no face animation.
	 * @param TargetSkeletonOrSkeletalMesh A Skeleton, or a Skeletal Mesh whose skeleton to check, as the export's target.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MetaHuman Animator|Performance")
	UE_API TArray<FString> GetCurvesMissingFromSkeleton(UMetaHumanPerformance* Performance, UObject* TargetSkeletonOrSkeletalMesh);

private:

	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
};

#undef UE_API
