// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRenderCommon.h"

#include "Editor.h"
#include "Engine/World.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphNode.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "Graph/Nodes/MovieGraphWarmUpSettingNode.h"
#include "HAL/FileManager.h"
#include "LevelSequence.h"
#include "UnrealCanvasRenderModule.h"
#include "MovieGraphImageSequenceOutputNode.h"
#include "MoviePipelineBlueprintLibrary.h"
#include "MovieRenderPipelineSettings.h"
#include "MoviePipelineQueueSubsystem.h"
#include "MoviePipelineQueue.h"
#include "MovieRenderPipelineDataTypes.h"
#include "Graph/MovieGraphRenderDataIdentifier.h"
#include "MoviePipelineUtils.h"
#include "MoviePipelinePIEExecutor.h"
#include "MovieScene.h"
#include "Misc/Paths.h"
#include "UObject/StrongObjectPtr.h"

/**
 * The render half, lifted out of the MCP tool it was written inside.
 *
 * See UnrealCanvasRender.Build.cs for why it is a module of its own. The change to the code itself was
 * small and entirely at the edges: every exit used to build an MCP tool result, so the only thing
 * that could render a sequence was an MCP tool. Now each exit fills an FSequenceRenderOutcome and
 * the caller decides what that means -- JSON content for MCP, artifacts for a Unreal Canvas node.
 */
namespace
{
/**
 * Steer Post-Process Material output into the per-branch subdirectory and
 * force 32-bit precision on every pass node in the graph.
 *
 * When a pass node (Deferred, Path Tracer, etc.) emits PPM samples, the renderer
 * stamps FilenameFormatOverride on each sample from GetPPMFileNameFormatString().
 * The downstream PNG output node honors that override instead of its own
 * FileNameFormat (MovieGraphFileOutputNode::DisambiguateFilename -> GetFinalFormatString),
 * so our spliced FileNameFormat is ignored for PPM-only branches and files land in the
 * render root with MRG's default {sequence_name}.{layer_name}.{renderer_sub_name}.{frame_number}.
 * We match the spliced PNG node's scheme by setting PPMFileNameFormat on every pass
 * node, adding {renderer_sub_name} so multiple PPMs on one pass disambiguate.
 *
 * The high-precision flag on each AdditionalPostProcessMaterials entry ensures data
 * passes (depth, normals, anything a user consumes as non-beauty) arrive at the PNG
 * output node as float pixels instead of being clamped to 8-bit by the accumulator.
 *
 * MRG declares these properties individually on UMovieGraphDeferredRenderPassNode and
 * UMovieGraphPathTracerRenderPassNode (not lifted to their common base), so we reach
 * them by name. If MRG renames one, the relevant block quietly no-ops and the data
 * pass silently regresses to 8-bit. The post-process pass list is reached in one place,
 * ForEachPostProcessPass in UnrealCanvasRenderCommon.cpp. See Engine/Plugins/MovieScene/
 * MovieRenderPipeline/Source/MovieRenderPipelineRenderPasses/Public/Graph/Nodes/
 * MovieGraphImagePassBaseNode.h and its Deferred/PathTracer subclasses.
 */
	/**
	 * One file per branch, named for it. The frame-number token the PNG format needs is absent on
	 * purpose: a video is one file, and leaving it in yields a name with a literal placeholder in it.
	 */
	const TCHAR* VideoFileNameFormat = TEXT("{branch_name}/{sequence_name}.{layer_name}");

	/** Set a node's FileNameFormat through reflection, since neither node has a usable public header. */
	void SetFileNameFormat(UMovieGraphNode* Node, const FString& Format)
	{
		if (Node == nullptr)
		{
			return;
		}
		UClass* Cls = Node->GetClass();
		FBoolProperty* OverrideProp = FindFProperty<FBoolProperty>(Cls, TEXT("bOverride_FileNameFormat"));
		FStrProperty* FormatProp = FindFProperty<FStrProperty>(Cls, TEXT("FileNameFormat"));
		if (OverrideProp && FormatProp)
		{
			OverrideProp->SetPropertyValue_InContainer(Node, true);
			FormatProp->SetPropertyValue_InContainer(Node, Format);
		}
	}

	/**
	 * Create MRG's own video output node for a codec, by script path.
	 *
	 * BOTH encoders are effectively private to their modules -- the TMV node's header is under Private/,
	 * and the MP4 node's public header includes one that is not -- so neither can be linked against, and
	 * reflection is the only way in. That turns out to be the better dependency anyway: the TMV encoder
	 * ships in the TmvMediaUtils plugin, which a host project may not have, and linking an absent plugin
	 * is a module that fails to LOAD rather than one that degrades. This module already learned that
	 * lesson once, from LevelSnapshots, during its own extraction.
	 *
	 * Same approach the splat preview takes to GaussianSplatFactory. A missing class is reported and
	 * declined, which the caller sees as "could not splice output nodes into any branch" rather than a
	 * render that silently writes nothing.
	 */
	UMovieGraphNode* MakeVideoNode(UMovieGraphConfig* Config, const TCHAR* ClassPath, const TCHAR* Label)
	{
		UClass* NodeClass = FindObject<UClass>(nullptr, ClassPath);
		if (NodeClass == nullptr)
		{
			UE_LOGF(LogUnrealCanvasRender, Warning,
				"[UnrealCanvasRender] %ls output requested but %ls is not available -- is its plugin enabled?",
				Label, ClassPath);
			return nullptr;
		}

		UMovieGraphNode* Node = Config->CreateNodeByClass(NodeClass);
		SetFileNameFormat(Node, VideoFileNameFormat);
		return Node;
	}

void SteerPpmOutputToPerBranchDirs(UMovieGraphConfig* WorkingConfig)
{
	static const TCHAR* PropOverridePpmFormat = TEXT("bOverride_PPMFileNameFormat");
	static const TCHAR* PropPpmFormat        = TEXT("PPMFileNameFormat");
	static const FString PPMFormat(TEXT("{branch_name}/frame.{layer_name}.{renderer_sub_name}.{frame_number}"));

	for (const TObjectPtr<UMovieGraphNode>& Node : WorkingConfig->GetNodes())
	{
		if (!Node)
		{
			continue;
		}
		UClass* Cls = Node->GetClass();
		FBoolProperty* OverrideProp = FindFProperty<FBoolProperty>(Cls, PropOverridePpmFormat);
		FStrProperty* FormatProp = FindFProperty<FStrProperty>(Cls, PropPpmFormat);
		if (OverrideProp && FormatProp)
		{
			OverrideProp->SetPropertyValue_InContainer(Node, true);
			FormatProp->SetPropertyValue_InContainer(Node, PPMFormat);
		}
	}

	UE::UnrealCanvasBridge::Render::ForcePpmHighPrecision(WorkingConfig);
}
}

namespace UE::UnrealCanvasBridge::Render
{

UMovieGraphNode* MakeOutputNodeForFormat(UMovieGraphConfig& Config, ESequenceRenderFormat Format, FName BranchLabel)
{
	/**
	 * The node IS the format, and MRG ships native encoders for all three -- which is the whole reason
	 * this is a choice of node rather than a post-process. The alternative, writing PNGs and running
	 * ffmpeg over them, means shipping a binary, shelling out to it, and re-encoding lossless frames to
	 * produce something the renderer can write directly.
	 *
	 * All three are MRG's own nodes. The depth pass's normalization is image operators on the pass
	 * (AddDepthNormalization), which every format that stores integers applies as it writes, so no
	 * format needs a Unreal Canvas subclass.
	 */
	switch (Format)
	{
	case ESequenceRenderFormat::Mp4:
		return MakeVideoNode(&Config, TEXT("/Script/MovieRenderPipelineMP4Encoder.MovieGraphMP4EncoderNode"), TEXT("MP4"));

	case ESequenceRenderFormat::Tmv:
		return MakeVideoNode(&Config, TEXT("/Script/MovieRenderPipelineTmvEncoder.MovieGraphTmvEncoderNode"), TEXT("TMV"));

	default:
	{
		UMovieGraphImageSequenceOutputNode_PNG* PngNode = Cast<UMovieGraphImageSequenceOutputNode_PNG>(
			Config.CreateNodeByClass(UMovieGraphImageSequenceOutputNode_PNG::StaticClass()));
		if (!PngNode)
		{
			return nullptr;
		}
		PngNode->bOverride_FileNameFormat = true;
		PngNode->FileNameFormat = TEXT("{branch_name}/frame.{layer_name}.{frame_number}");

		// MRG merges this node with any .png Sequence node the preset has on the branch, and the overrides set here,
		// nearest the outputs, win. Data passes must reach the file as rendered: no color transform, no burn-in.
		PngNode->bOverride_OCIOConfiguration = true;
		PngNode->bOverride_bEnableBurnIn = true;
		PngNode->bEnableBurnIn = false;
		return PngNode;
	}
	}
}

void RenderSequenceAsync(
	ULevelSequence* SequenceToRender,
	TStrongObjectPtr<ULevelSequence> TransientKeepAlive,
	const FString& SequenceName,
	float CameraAspect,
	const TSharedPtr<FJsonObject>& Params,
	TSharedPtr<FRenderTicket> Ticket,
	TFunction<void(const FSequenceRenderOutcome&)> OnComplete,
	ESequenceRenderFormat Format,
	int32 WarmUpFrames,
	// Optional: anything the caller needs rooted for the ENTIRE async render. The reposition path
	// passes its Level Snapshot here so the snapshot (and its transient World Partition world) cannot
	// be GC'd mid-render -- independent of the bounded FSnapshotHold ring, which a burst of concurrent
	// captures could otherwise evict.
	TStrongObjectPtr<UObject> ExtraKeepAlive,
	UMovieSceneSubSection* FocusedSubSection)
{
	// Declared before the first exit so that every early return goes through it, and so a new error
	// branch cannot quietly return without telling the caller anything.
	auto Fail = [&OnComplete](const FString& Message)
	{
		FSequenceRenderOutcome Outcome;
		Outcome.Error = Message;
		OnComplete(Outcome);
	};

	if (!SequenceToRender)
	{
		Fail(TEXT("No sequence to render."));
		return;
	}

	FString PresetPathOverride;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("PresetPath"), PresetPathOverride);
	}

	// Viewport look: see FUnrealCanvasViewportLook. Refused before any graph is loaded;
	// applied to the duplicate below, since this path bypasses Quick Render.
	FUnrealCanvasViewportLook ViewportLook;
	{
		FString LookError;
		if (!ResolveViewportLook(Params, ViewportLook, LookError))
		{
			Fail(LookError);
			return;
		}
	}

	// -- Load + duplicate preset, apply variable overrides --
	UMovieGraphConfig* PresetConfig = LoadMRGPreset(PresetPathOverride);
	if (!PresetConfig)
	{
		Fail(TEXT("No MRG preset configured. Set one in Editor Preferences > Plugins > Unreal Canvas > Movie Render Graph."));
		return;
	}

	TMap<TObjectPtr<UMovieGraphConfig>, TObjectPtr<UMovieGraphConfig>> DuplicatedGraphs;
	// Global ::MoviePipeline — inside namespace UE::UnrealCanvasBridge::Private an
	// unqualified MoviePipeline:: would bind to UE::MoviePipeline (no such symbol).
	UMovieGraphConfig* WorkingConfigRaw = ::MoviePipeline::DuplicateConfigRecursive(PresetConfig, DuplicatedGraphs);
	if (!WorkingConfigRaw)
	{
		Fail(TEXT("Failed to duplicate MRG config."));
		return;
	}

	ApplyVariableOverrides(WorkingConfigRaw, Params);
	AddDepthNormalization(WorkingConfigRaw);
	{
		FString LookError;
		if (!ApplyViewportLookToConfig(WorkingConfigRaw, ViewportLook, LookError))
		{
			Fail(LookError);
			return;
		}
	}

	// -- Pick an output directory for this render --
	const FString RenderId = FGuid::NewGuid().ToString(EGuidFormats::Short);
	const FString OutputDir = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasSequenceRender"), RenderId));
	IFileManager::Get().MakeDirectory(*OutputDir, /*Tree=*/true);

	// -- Override the global OutputDirectory so we know exactly where frames land --
	{
		static const FName GlobalsBranch(TEXT("Globals"));
		UMovieGraphNode* GlobalsOutputNode = WorkingConfigRaw->GetNodeForBranch(
			UMovieGraphGlobalOutputSettingNode::StaticClass(), GlobalsBranch);
		UMovieGraphGlobalOutputSettingNode* GlobalOutputSettings =
			Cast<UMovieGraphGlobalOutputSettingNode>(GlobalsOutputNode);
		if (!GlobalOutputSettings)
		{
			Fail(TEXT("The configured MRG preset has no Global Output Setting node on the Globals branch. "
			"Add one (right-click the Globals branch in the graph editor) and try again."));
			return;
		}
		GlobalOutputSettings->bOverride_OutputDirectory = true;
		GlobalOutputSettings->OutputDirectory.Path = OutputDir;
	}

	// -- Conform output resolution to the supplied camera aspect (<=0 → preset default) --
	{
		FIntPoint Conformed;
		FString ConformErr;
		if (ConformRenderResolution(WorkingConfigRaw, Params, CameraAspect, Conformed, ConformErr))
		{
			UE_LOGF(LogUnrealCanvasRender, Log,
				"[UnrealCanvasRender] Sequence render output resolution %dx%d.", Conformed.X, Conformed.Y);
		}
		else
		{
			UE_LOGF(LogUnrealCanvasRender, Warning,
				"[UnrealCanvasRender] Skipped sequence output-resolution conform: %ls", *ConformErr);
		}
	}

	/**
	 * Splice the chosen output node into each render-layer branch.
	 *
	 * The node is what decides the format, and MRG ships native encoders for all three, so "give me an
	 * mp4" is a different node rather than a post-process. That matters more than it sounds: the
	 * alternative -- write PNGs, then run ffmpeg over them -- means shipping a binary, shelling out to
	 * it, and re-encoding lossless frames to produce something the renderer could have written directly.
	 *
	 * PNG stays the default, because a depth or normal pass is DATA, not a picture: it needs the
	 * high-precision path that SteerPpmOutputToPerBranchDirs turns on, and encoding it to H.264 would
	 * quantise the very values a downstream model reads.
	 */
	TArray<FString> BranchNames;
	const int32 NumSpliced = SpliceOutputNodePerBranch(
		WorkingConfigRaw,
		[&](FName BranchLabel) -> UMovieGraphNode*
		{
			return MakeOutputNodeForFormat(*WorkingConfigRaw, Format, BranchLabel);
		},
		&BranchNames);
	if (NumSpliced == 0)
	{
		Fail(TEXT("Could not splice output nodes into any MRG branch. Check the preset's output branches."));
		return;
	}

	// Only for the frame path, which writes data passes from 32-bit float pixels. A video encoder takes
	// 8-bit anyway, so asking for high precision there costs memory and changes nothing that reaches the
	// file. A depth pass renders at high precision regardless, for its image operators.
	if (Format == ESequenceRenderFormat::PngFrames)
	{
		SteerPpmOutputToPerBranchDirs(WorkingConfigRaw);
	}

	// -- Statically enumerate the captures each branch should produce --
	// Evaluated on the exact config being rendered (variables already applied), so the
	// outcome's consumer can attribute on-disk frame streams to captures. Soft-fail:
	// an empty map degrades attribution, not the render.
	TMap<FString, FExpectedBranchCaptures> ExpectedCaptures = EnumerateExpectedCaptureMap(WorkingConfigRaw);

	// -- Warm-up frames (reposition): run the engine WITH the sequence active for a
	// few frames before writing frame 0, so the possessed/spawned actors settle at
	// their t=0 (A) pose and TAA/Lumen converge. Without this, MRG writes the very
	// first frame from the un-evaluated LIVE scene — objects at their CURRENT (B)
	// pose — which ghosts the end-state over the start of the clip and confuses the
	// downstream video generator. Find-or-insert a WarmUp node on the Globals branch
	// (InsertBefore the graph's Output node). Skipped for normal sequence renders
	// (WarmUpFrames == 0) so their behavior is unchanged. --
	if (WarmUpFrames > 0)
	{
		static const FName GlobalsBranch(TEXT("Globals"));
		UMovieGraphWarmUpSettingNode* WarmUp = Cast<UMovieGraphWarmUpSettingNode>(
			WorkingConfigRaw->GetNodeForBranch(UMovieGraphWarmUpSettingNode::StaticClass(), GlobalsBranch));
		if (!WarmUp)
		{
			WarmUp = Cast<UMovieGraphWarmUpSettingNode>(WorkingConfigRaw->InsertBefore(
				WorkingConfigRaw->GetOutputNode(), UMovieGraphWarmUpSettingNode::StaticClass(),
				UMovieGraphNode::GlobalsPinName));
		}
		if (WarmUp)
		{
			WarmUp->bOverride_NumWarmUpFrames = true;
			WarmUp->NumWarmUpFrames = WarmUpFrames;
			// CRITICAL for reposition: warm up AT frame 0 (emulate-motion-blur mode),
			// not the default "walk towards frame 0 from before the shot". Our moved
			// objects are possessables whose transform section only covers [0, end];
			// before frame 0 they fall back to their LIVE (B) pose, so the default
			// walk-up builds TAA/temporal history at B — which then ghosts the
			// end-state over the first written frames (A) until it converges. Warming
			// up at frame 0 builds the history at A, so frame 0 is clean.
			WarmUp->bOverride_bEmulateMotionBlur = true;
			WarmUp->bEmulateMotionBlur = true;
			UE_LOGF(LogUnrealCanvasRender, Log,
				"[UnrealCanvasRender] Reposition render: %d warm-up frames (at frame 0) before the first written frame.", WarmUpFrames);
		}
		else
		{
			UE_LOGF(LogUnrealCanvasRender, Warning,
				"[UnrealCanvasRender] Reposition render: could not add a WarmUp node to the MRG config; "
				"first-frame ghosting may persist.");
		}
	}

	// -- Shared state kept alive across the async callback --
	struct FSeqState
	{
		TStrongObjectPtr<UMovieGraphConfig> WorkingConfig;
		TStrongObjectPtr<UMoviePipelineQueue> PrivateQueue;
		// A transient sequence (camera override or reposition) kept alive across the
		// render so the Job's soft path resolves to it. Null for a saved asset.
		TStrongObjectPtr<ULevelSequence> TransientSequence;
		// A Level Snapshot rooted for the render's lifetime (reposition path) so GC
		// can't tear its transient WP world down mid-render. Null otherwise.
		TStrongObjectPtr<UObject> ExtraKeepAlive;
		TFunction<void(const FSequenceRenderOutcome&)> OnComplete;
		FString OutputDir;
		TArray<FString> BranchNames;
		float Fps = 24.f;
		FString SequenceName;
		TMap<FString, FExpectedBranchCaptures> ExpectedCaptures;
		bool bCompleted = false;
		/** Filled from FMoviePipelineOutputData: what the pipeline reports having written. */
		TMap<FString, TArray<FString>> FilesByBranch;

		FViewportPilotSnapshot PilotSnapshot;
	};
	TSharedPtr<FSeqState> State = MakeShared<FSeqState>();
	State->WorkingConfig.Reset(WorkingConfigRaw);
	State->TransientSequence = MoveTemp(TransientKeepAlive);
	State->ExtraKeepAlive = MoveTemp(ExtraKeepAlive);
	State->OnComplete = OnComplete;
	State->OutputDir = OutputDir;
	State->BranchNames = MoveTemp(BranchNames);
	State->ExpectedCaptures = MoveTemp(ExpectedCaptures);
	State->SequenceName = SequenceName;
	if (UMovieScene* MovieScene = SequenceToRender->GetMovieScene())
	{
		State->Fps = MovieScene->GetDisplayRate().AsDecimal();
	}

	// -- Build and submit the render job (matches MRG Quick Render's private-queue path) --
	UMoviePipelineQueueSubsystem* QueueSub =
		GEditor->GetEditorSubsystem<UMoviePipelineQueueSubsystem>();
	if (!QueueSub)
	{
		Fail(TEXT("MoviePipelineQueueSubsystem not available."));
		return;
	}
	UMoviePipelineQueue* PrivateQueue = NewObject<UMoviePipelineQueue>(GetTransientPackage());
	State->PrivateQueue.Reset(PrivateQueue);

	UMoviePipelineExecutorJob* Job = PrivateQueue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
	if (!Job)
	{
		Fail(TEXT("Failed to allocate MRG job."));
		return;
	}
	Job->JobName = TEXT("Unreal Canvas Sequence Render");
	Job->SetSequence(FSoftObjectPath{SequenceToRender});

	/**
	 * A render needs a MAP, and saying so beats letting MRG decline the job.
	 *
	 * Without one the executor accepts the queue, logs "starting job [1/1]", finishes 0 jobs two
	 * milliseconds later and hands back nothing -- which surfaced as "failed to start sequence render
	 * executor", pointing at the executor rather than at the empty level it was asked to render. That
	 * cost a round of debugging on a project that simply had no .umap in it.
	 *
	 * Checked here rather than trusted to the caller because every caller reaches it the same way: a
	 * Unreal Canvas node renders whatever level the user has open, and "none" is a state a node graph can be
	 * in perfectly easily.
	 */
	UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
	const FString MapPackage = EditorWorld ? EditorWorld->GetOutermost()->GetName() : FString();
	UE_LOGF(LogUnrealCanvasRender, Log, "[UnrealCanvasRender] Rendering against map '%ls'.", *MapPackage);

	// A SAVED map, not merely a world. An untitled level lives in /Temp/ and a brand-new editor has one
	// by default, so "is there a world" answers yes on exactly the project that cannot render -- the
	// executor then accepts the queue, finishes 0 jobs two milliseconds later and returns nothing, which
	// surfaces as a complaint about the executor rather than about the empty level it was handed.
	if (EditorWorld == nullptr || MapPackage.IsEmpty()
		|| MapPackage.StartsWith(TEXT("/Temp/")) || EditorWorld->GetOutermost() == GetTransientPackage())
	{
		Fail(TEXT("No saved level is open to render. Open (and save) the level you want rendered, then try again."));
		return;
	}
	Job->Map = FSoftObjectPath{EditorWorld};
	Job->SetGraphPreset(WorkingConfigRaw);

	// -- Sequencer-focus shot mask --
	// Rendering "the open sequence" while Sequencer is drilled into a shot means render THAT shot, not
	// the whole root sequence -- but still in root context, so the root sequence's trims/offsets on the shot (its frame
	// range) apply. Pre-populate the shot list and disable every shot whose sub-section chain doesn't pass
	// through the focused sub-section. The graph pipeline re-syncs the shot list at job start but
	// preserves bEnabled for shots it re-finds (matched by inner/outer name), and skips shots where
	// ShouldRender() is false.
	if (FocusedSubSection)
	{
		bool bShotsChanged = false;
		UMoviePipelineBlueprintLibrary::UpdateJobShotListFromSequence(SequenceToRender, Job, bShotsChanged);
		int32 NumEnabled = 0;
		for (UMoviePipelineExecutorShot* Shot : Job->ShotInfo)
		{
			if (!Shot)
			{
				continue;
			}
			Shot->bEnabled = ShotIsInsideSubSection(Shot, FocusedSubSection);
			if (Shot->bEnabled)
			{
				++NumEnabled;
			}
		}
		if (NumEnabled == 0)
		{
			Fail(NoFocusedShotsError(FocusedSubSection, SequenceToRender->GetName()));
			return;
		}
		UE_LOGF(LogUnrealCanvasRender, Log,
			"[UnrealCanvasRender] Sequence render: Sequencer is focused on '%ls' - rendering %d of %d shot(s).",
			*FocusedSequenceName(FocusedSubSection), NumEnabled, Job->ShotInfo.Num());
	}

	// Snapshot any active actor-pilot/lock before the PIE executor takes over;
	// restored after the render (engine post-render restore forgets it).
	State->PilotSnapshot = CaptureViewportPilot();

	UMoviePipelineExecutorBase* Executor =
		QueueSub->RenderQueueInstanceWithExecutor(PrivateQueue, UMoviePipelinePIEExecutor::StaticClass());
	if (!Executor)
	{
		Fail(TEXT("Failed to start sequence render executor."));
		return;
	}

	/**
	 * Record what the pipeline says it WROTE, rather than listing the directory afterwards.
	 *
	 * `FMoviePipelineOutputData::RenderPassData` is filled by the pipeline as each file lands, so it is
	 * the renderer's own account of its output. Scanning the directory was only ever nearly right: it
	 * counted every .png under a branch, so re-rendering into a directory that already had frames
	 * silently adopted the previous run's, and a format that writes ONE file per branch has nothing to
	 * count at all -- an mp4 path built that way would have reported zero passes on a successful render.
	 *
	 * Keyed back to the branch by the pass identifier's name, which is what the branch was called when
	 * the output node was spliced into it.
	 */
	if (UMoviePipelinePIEExecutor* PIEExecutor = Cast<UMoviePipelinePIEExecutor>(Executor))
	{
		PIEExecutor->OnIndividualJobWorkFinished().AddLambda(
			[State](FMoviePipelineOutputData Results)
		{
			// GraphData, not ShotData: the latter is the legacy Movie Pipeline path and is empty for
			// every graph job. One entry per shot, and a Unreal Canvas render is one shot -- but appended
			// across all of them rather than assuming index 0, since assuming it would silently drop
			// output the moment a sequence gained a second shot.
			for (const FMovieGraphRenderOutputData& ShotOutput : Results.GraphData)
			{
				for (const TPair<FMovieGraphRenderDataIdentifier, FMovieGraphRenderLayerOutputData>& Pair : ShotOutput.RenderLayerData)
				{
					// Keyed on the ROOT BRANCH rather than the layer name: the branch is what the output
					// node was spliced into and what BranchNames holds, while a layer name is
					// user-defined in the graph and can repeat across branches.
					State->FilesByBranch.FindOrAdd(Pair.Key.RootBranchName.ToString()).Append(Pair.Value.FilePaths);
				}
			}
		});
	}

	Executor->OnExecutorFinished().AddLambda(
		[State, Ticket = MoveTemp(Ticket)](UMoviePipelineExecutorBase* /*Executor*/, bool bSuccess) mutable
	{
		if (State->bCompleted)
		{
			return;
		}
		State->bCompleted = true;

		RestoreViewportPilot(State->PilotSnapshot);

		State->WorkingConfig.Reset();
		State->PrivateQueue.Reset();
		State->TransientSequence.Reset();
		// Release the snapshot now the render is done — it (and its transient WP world)
		// no longer needs rooting; GC at a safe idle point is fine.
		State->ExtraKeepAlive.Reset();

		// Release the render queue so the next queued render can start; the final-
		// result work below only touches on-disk frames + State, no MRG state.
		Ticket.Reset();

		if (!bSuccess)
		{
			// Built inline rather than through the local Fail helper: that one closes over the
			// function's own OnComplete by reference, and this runs long after the function returned.
			FSequenceRenderOutcome Failed;
			Failed.Error = TEXT("Sequence render executor reported failure. Check the Output Log for MRG errors.");
			State->OnComplete(Failed);
			return;
		}

		FSequenceRenderOutcome Outcome;
		Outcome.bSucceeded = true;
		Outcome.OutputDir = State->OutputDir;
		Outcome.BranchNames = MoveTemp(State->BranchNames);
		Outcome.FilesByBranch = MoveTemp(State->FilesByBranch);
		Outcome.Fps = State->Fps;
		Outcome.SequenceName = State->SequenceName;
		Outcome.ExpectedCaptures = MoveTemp(State->ExpectedCaptures);
		State->OnComplete(Outcome);
	});
}

} // namespace UE::UnrealCanvasBridge::Render
