// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoviePipelinePIEExecutor.h"
#include "MoviePipelinePIEInitializationScreen.h"
#include "MoviePipelinePrimaryConfig.h"
#include "MoviePipelineShotConfig.h"
#include "MoviePipeline.h"
#include "MoviePipelineGameOverrideSetting.h"
#include "MoviePipelineOutputSetting.h"
#include "MoviePipelinePostRenderFileDisplayProcessor.h"
#include "MovieRenderPipelineCoreModule.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/CoreDelegates.h"
#include "Containers/Ticker.h"
#include "MovieRenderPipelineDataTypes.h"
#include "MovieRenderPipelineSettings.h"
#include "Editor/EditorEngine.h"
#include "Editor/EditorEngineDelegates.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Subsystems/EditorSubsystemBlueprintLibrary.h"
#include "MoviePipelineQueue.h"
#include "MoviePipelineBlueprintLibrary.h"
#include "MoviePipelinePIEExecutorSettings.h"
#include "MoviePipelineEditorBlueprintLibrary.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "MessageLogModule.h"
#include "Logging/MessageLog.h"
#include "Graph/MovieGraphBlueprintLibrary.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/MovieRenderGraphEditorSettings.h"
#include "Graph/Nodes/MovieGraphGlobalGameOverrides.h"
#include "LevelSequence.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "RHIShaderPlatform.h"
#include "SceneInterface.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoviePipelinePIEExecutor)

#define LOCTEXT_NAMESPACE "MoviePipelinePIEExecutor"

const TArray<FString> UMoviePipelinePIEExecutor::FValidationMessageGatherer::AllowList = { "LogMovieRenderPipeline", "LogMovieRenderPipelineIO", "LogMoviePipelineExecutor", "LogImageWriteQueue", "LogAppleProResMedia", "LogAvidDNxMedia"};

UMoviePipelinePIEExecutor::FValidationMessageGatherer::FValidationMessageGatherer()
	: FOutputDevice()
	, ExecutorLog()
{
	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");
	FMessageLogInitializationOptions MessageLogOptions;
	MessageLogOptions.bShowPages = true;
	MessageLogOptions.bAllowClear = true;
	MessageLogOptions.MaxPageCount = 10;
	MessageLogOptions.bShowFilters = true;
	MessageLogModule.RegisterLogListing("MoviePipelinePIEExecutor", LOCTEXT("MoviePipelineExecutorLogLabel", "High Quality Media Export"));

	ExecutorLog = MakeUnique<FMessageLog>("MoviePipelinePIEExecutor");
}

void UMoviePipelinePIEExecutor::FValidationMessageGatherer::Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const class FName& Category)
{
	for (const FString& AllowedCategory : AllowList)
	{
		if (Category.ToString().Equals(AllowedCategory))
		{
			if (Verbosity == ELogVerbosity::Warning)
			{
				ExecutorLog->Warning(FText::FromString(FString(V)));
			}
			else if (Verbosity == ELogVerbosity::Error)
			{
				ExecutorLog->Error(FText::FromString(FString(V)));
			}
			return;
		}
	}
}

UMoviePipelinePIEExecutor::UMoviePipelinePIEExecutor()
	: UMoviePipelineLinearExecutorBase()
	, bRenderOffscreen(false)
	, RemainingInitializationFrames(-1)
	, bPreviousUseFixedTimeStep(false)
	, PreviousFixedTimeStepDelta(1 / 30.0)
	, InitializationScreen(MakeUnique<FMoviePipelinePIEInitializationScreen>())
	, bAllowUnsavedLevels(false)
{
	if (!IsTemplate() && FSlateApplication::IsInitialized())
	{
		if (!FApp::CanEverRender() || FSlateApplication::Get().IsRenderingOffScreen())
		{
			SetIsRenderingOffscreen(true);
		}
	}
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS // Allow deprecated OnIndividualJobFinishedDelegate to destruct.
UMoviePipelinePIEExecutor::~UMoviePipelinePIEExecutor() = default;
PRAGMA_ENABLE_DEPRECATION_WARNINGS

void UMoviePipelinePIEExecutor::SetAllowUsingUnsavedLevels(const bool bShouldAllow)
{
	UE_LOGF(LogMovieRenderPipeline, Log, "Updating the PIE Executor to allow using unsaved levels.");
	
	bAllowUnsavedLevels = bShouldAllow;
}

void UMoviePipelinePIEExecutor::ClearInitializationScreen()
{
	if (ActiveMoviePipeline)
	{
		ActiveMoviePipeline->OnMoviePipelineEngineSystemsFlushed().RemoveAll(this);
	}

	InitializationScreen->Stop();
}

void UMoviePipelinePIEExecutor::InitializeActivePipeline(UMoviePipelineExecutorJob* InJob)
{
	if (!ActiveMoviePipeline)
	{
		return;
	}

	OnIndividualJobStartedImpl(InJob);

	if (InitializationScreen->IsActive())
	{
		ActiveMoviePipeline->OnMoviePipelineEngineSystemsFlushed().AddUObject(this, &UMoviePipelinePIEExecutor::OnEngineSystemsFlushed);
	}

	if (UMoviePipeline* PipelineAsLegacy = Cast<UMoviePipeline>(ActiveMoviePipeline))
	{
		PipelineAsLegacy->Initialize(InJob);
		if (CustomInitializationTime.IsSet())
		{
			PipelineAsLegacy->SetInitializationTime(CustomInitializationTime.GetValue());
		}
	}
	else if (UMovieGraphPipeline* PipelineAsGraph = Cast<UMovieGraphPipeline>(ActiveMoviePipeline))
	{
		PipelineAsGraph->Initialize(InJob, FMovieGraphInitConfig());
		if (CustomInitializationTime.IsSet())
		{
			PipelineAsGraph->SetInitializationTime(CustomInitializationTime.GetValue());
		}
	}
}

void UMoviePipelinePIEExecutor::OnEngineSystemsFlushed()
{
	// Engine systems being flushed is the last bit of "initialization" that the initialization screen needs to capture.
	ClearInitializationScreen();
}

void UMoviePipelinePIEExecutor::UnbindPIEStartupDelegates()
{
	UE::Editor::PIE::OnCancel.RemoveAll(this);
	UE::Editor::PIE::OnPostStarted.RemoveAll(this);
	UE::Editor::PIE::OnPreEnd.RemoveAll(this);

	if (PIEStartupWatchdogHandle.IsValid())
	{
		FCoreDelegates::OnBeginFrame.Remove(PIEStartupWatchdogHandle);
		PIEStartupWatchdogHandle.Reset();
	}
}

void UMoviePipelinePIEExecutor::UnbindAllPIEDelegates()
{
	UnbindPIEStartupDelegates();
	UE::Editor::PIE::OnEnd.RemoveAll(this);
	FCoreDelegates::OnBeginFrame.RemoveAll(this);
}

void UMoviePipelinePIEExecutor::RestoreEditorState()
{
	FApp::SetUseFixedTimeStep(bPreviousUseFixedTimeStep);
	FApp::SetFixedDeltaTime(PreviousFixedTimeStepDelta);

	ValidationMessageGatherer.StopGathering();
	ValidationMessageGatherer.OpenLog();
}

void UMoviePipelinePIEExecutor::FailPIEStartup(const FText& InFailureReason)
{
	UnbindAllPIEDelegates();
	ClearInitializationScreen();

	if (FSlateApplication::IsInitialized())
	{
		if (const TSharedPtr<SWindow> CustomWindow = WeakCustomWindow.Pin())
		{
			FSlateApplication::Get().RequestDestroyWindow(CustomWindow.ToSharedRef());
		}
	}
	WeakCustomWindow.Reset();

	RestoreEditorState();
	FailCurrentJob(InFailureReason);
}

void UMoviePipelinePIEExecutor::FailCurrentJob(const FText& InFailureReason)
{
	// A failed job still owns the queue until its deferred continuation finishes.
	bIsRendering = true;

	UE_LOGF(LogMovieRenderPipeline, Error, "%ls", *InFailureReason.ToString());
	OnPipelineErrored(nullptr, true, InFailureReason);

	FMoviePipelineOutputData OutputData;
	OutputData.bSuccess = false;
	if (Queue && Queue->GetJobs().IsValidIndex(CurrentPipelineIndex))
	{
		OutputData.Job = Queue->GetJobs()[CurrentPipelineIndex];
	}
	OnIndividualJobFinishedImpl(OutputData);

	// Deferred so the next job's PIE request isn't made from inside Start() or a PIE startup callback.
	GEditor->GetTimerManager()->SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &UMoviePipelinePIEExecutor::OnIndividualPipelineFinished, static_cast<UMoviePipeline*>(nullptr)));
}

void UMoviePipelinePIEExecutor::Start(const UMoviePipelineExecutorJob* InJob)
{
	Super::Start(InJob);

	// Every PIE executor waiting on OnPostStarted attaches its pipeline to whichever PIE world starts next. If a play
	// session request is already queued (ie: another render was started this frame), running this render as well would
	// put multiple pipelines in the same world, all driving the same shots.
	if (GEditor->IsPlaySessionRequestQueued())
	{
		const FText FailureReason = LOCTEXT("PlaySessionAlreadyQueuedFailure", "A Play In Editor session is already starting (most likely for another render). Wait for the current render to finish before starting another.");

		// Every remaining job would hit the same conflict, so abort the queue after this job reports its failure.
		bIsCanceling = true;
		FailCurrentJob(FailureReason);
		return;
	}

	ULevelSequence* LevelSequence = Cast<ULevelSequence>(InJob->Sequence.TryLoad());
	if (!LevelSequence)
	{
		const FText FailureReason = FText::Format(LOCTEXT("InvalidSequenceFailure", "Job '{0}' has an invalid/null sequence ('{1}')."),
			FText::FromString(InJob->JobName), FText::FromString(InJob->Sequence.ToString()));
		PrePIEFailureReasons.Add(FailureReason);
		FailCurrentJob(FailureReason);
		return;
	}

	// Check for unsaved maps. It's pretty rare that someone actually wants to execute on an unsaved map,
	// and it catches the much more common case of adding the job to an unsaved map and then trying to render
	// from a newly loaded map, PIE startup will fail because the map is no longer valid.
	// Note that opting-in to allowing unsaved levels is permitted (Quick Render is a good example of when this is OK).
	const bool bAllMapsValid = UMoviePipelineEditorBlueprintLibrary::IsMapValidForRemoteRender(Queue->GetJobs());
	if (!bAllMapsValid && !bAllowUnsavedLevels)
	{
		const FText FailureReason = LOCTEXT("UnsavedMapFailureDialog", "One or more jobs in the queue have an unsaved map as their target map. Maps must be saved at least once before rendering, and then the job must be manually updated to point to the newly saved map.");

		// This check covers every job in the queue, so after this job reports its failure the queue is aborted rather than
		// moved on. The reason joins any earlier validation failures in the single dialog shown when the queue finishes.
		bIsCanceling = true;
		PrePIEFailureReasons.Add(FailureReason);
		FailCurrentJob(FailureReason);
		return;
	}

	// PIE startup can't recover from a map that fails to load: it blocks on a modal dialog and leaves a partially started
	// session behind, so catch missing maps before requesting PIE.
	const FString MapPackageName = InJob->Map.GetLongPackageName();
	if (!InJob->Map.IsNull() && !FindPackage(nullptr, *MapPackageName) && !FPackageName::DoesPackageExist(MapPackageName))
	{
		const FText FailureReason = FText::Format(LOCTEXT("MissingMapFailure", "Job '{0}' targets a map that doesn't exist ('{1}')."),
			FText::FromString(InJob->JobName), FText::FromString(InJob->Map.ToString()));
		PrePIEFailureReasons.Add(FailureReason);
		FailCurrentJob(FailureReason);
		return;
	}

	// The PIE world takes the editor's preview platform when it is created, so the platform has to change first.
	if (BeginPreviewPlatformChange(InJob))
	{
		return;
	}

	StartPlaySession(InJob);
}

namespace UE::MoviePipeline::PIEExecutor::Private
{
	// A play session on a map other than the editor's moves that map's inactive world to the preview platform so the play
	// world copies it (UGameInstance::InitializeForPlayInEditor), and nothing moves it back. Once a preview change stops the
	// editor from keeping that platform's shaders current, the world's scene goes stale and the next update of it asserts.
	// Inactive worlds otherwise stay on the max RHI shader platform, which is always kept current, so return them there
	// before each change.
	static void ReturnInactiveWorldsToMaxShaderPlatform()
	{
		TArray<UWorld*> InactiveWorldsOffMaxPlatform;
		for (TObjectIterator<UWorld> It; It; ++It)
		{
			UWorld* World = *It;
			if (World->WorldType == EWorldType::Inactive && World->Scene && World->Scene->GetShaderPlatform() != GMaxRHIShaderPlatform)
			{
				InactiveWorldsOffMaxPlatform.Add(World);
			}
		}

		for (UWorld* World : InactiveWorldsOffMaxPlatform)
		{
			World->ShaderPlatformChanged(GMaxRHIShaderPlatform, /*bShowSlowProgressDialog*/ false);
		}
	}
}

bool UMoviePipelinePIEExecutor::BeginPreviewPlatformChange(const UMoviePipelineExecutorJob* InJob)
{
	const FName JobPreviewPlatform = UMovieGraphGlobalGameOverridesNode::GetPreviewPlatformOverride(InJob);
	if (JobPreviewPlatform.IsNone())
	{
		RestorePreviewPlatform();
		return false;
	}

	if (JobPreviewPlatform == UEditorSubsystemBlueprintLibrary::GetPreviewPlatformName())
	{
		return false;
	}

	if (!PreviewPlatformBeforeQueue)
	{
		PreviewPlatformBeforeQueue = MakeUnique<FPreviewPlatformInfo>(GEditor->PreviewPlatform);
	}

	UE_LOGF(LogMovieRenderPipeline, Log, "Switching the editor to the preview platform '%ls' for job [%d/%d] and waiting for its shaders.",
		*JobPreviewPlatform.ToString(), CurrentPipelineIndex + 1, Queue->GetJobs().Num());

	// The wait can take minutes the first time a platform's shaders compile; the queue is busy throughout.
	bIsRendering = true;

	UE::MoviePipeline::PIEExecutor::Private::ReturnInactiveWorldsToMaxShaderPlatform();

	PreviewPlatformJob = InJob;
	PreviewPlatformAction = USetPreviewPlatformAndWaitForCompletionAction::SetPreviewPlatformAndWaitForCompletion(JobPreviewPlatform);
	PreviewPlatformAction->Completed.AddDynamic(this, &UMoviePipelinePIEExecutor::OnPreviewPlatformReady);
	PreviewPlatformAction->Failed.AddDynamic(this, &UMoviePipelinePIEExecutor::OnPreviewPlatformFailed);
	PreviewPlatformAction->Activate();
	return true;
}

void UMoviePipelinePIEExecutor::OnPreviewPlatformReady(FName PreviewPlatformName)
{
	PreviewPlatformAction = nullptr;
	const UMoviePipelineExecutorJob* WaitingJob = PreviewPlatformJob.Get();
	PreviewPlatformJob.Reset();

	if (!Queue || !Queue->GetJobs().IsValidIndex(CurrentPipelineIndex))
	{
		FailCurrentJob(FText::Format(LOCTEXT("PreviewPlatformOutOfBoundsFailure", "The job index is out of bounds after switching to the preview platform '{0}', did you modify the Queue while rendering was happening?"),
			FText::FromName(PreviewPlatformName)));
		return;
	}

	if (bIsCanceling || bIsCancelingCurrentJob)
	{
		FailCurrentJob(FText::Format(LOCTEXT("PreviewPlatformCanceled", "Job [{0}/{1}] was canceled while the editor switched to its preview platform '{2}'."),
			FText::AsNumber(CurrentPipelineIndex + 1), FText::AsNumber(Queue->GetJobs().Num()), FText::FromName(PreviewPlatformName)));
		return;
	}

	// A script can reorder or edit the queue during the wait. A different job at the index must not render on this job's
	// platform, so start the index again for it to get its own; the job that waited runs when the queue reaches it.
	if (Queue->GetJobs()[CurrentPipelineIndex] != WaitingJob)
	{
		UE_LOGF(LogMovieRenderPipeline, Warning, "The queue changed while the editor switched to the preview platform '%ls'. Starting job [%d/%d] again for the job now at that index.",
			*PreviewPlatformName.ToString(), CurrentPipelineIndex + 1, Queue->GetJobs().Num());
		--JobsStarted;
		StartPipelineByIndex(CurrentPipelineIndex);
		return;
	}

	UE_LOGF(LogMovieRenderPipeline, Log, "The editor is on the preview platform '%ls'.", *PreviewPlatformName.ToString());
	StartPlaySession(Queue->GetJobs()[CurrentPipelineIndex]);
}

void UMoviePipelinePIEExecutor::OnPreviewPlatformFailed(FName PreviewPlatformName)
{
	PreviewPlatformAction = nullptr;
	PreviewPlatformJob.Reset();

	const FText FailureReason = FText::Format(LOCTEXT("PreviewPlatformFailure", "Could not switch the editor to the preview platform '{0}'. Check that it is listed in the Preview Platform menu and that no other preview platform change is in progress."),
		FText::FromName(PreviewPlatformName));
	PrePIEFailureReasons.Add(FailureReason);
	FailCurrentJob(FailureReason);
}

namespace UE::MoviePipeline::PIEExecutor::Private
{
	static void RestoreEditorPreviewPlatform(const FPreviewPlatformInfo& PreviousPreviewPlatform)
	{
		if (!GEditor)
		{
			return;
		}

		// Matches() leaves out whether the preview is active. A switch that failed left the editor where it was.
		const FPreviewPlatformInfo& CurrentPreviewPlatform = GEditor->PreviewPlatform;
		if (CurrentPreviewPlatform.Matches(PreviousPreviewPlatform) && CurrentPreviewPlatform.bPreviewShaderPlatformActive == PreviousPreviewPlatform.bPreviewShaderPlatformActive)
		{
			return;
		}

		UE_LOGF(LogMovieRenderPipeline, Log, "Switching the editor back to the preview platform it had before the render.");
		ReturnInactiveWorldsToMaxShaderPlatform();
		GEditor->SetPreviewPlatform(PreviousPreviewPlatform, /*bSaveSettings*/ false);
	}
}

void UMoviePipelinePIEExecutor::RestorePreviewPlatform()
{
	if (const TUniquePtr<FPreviewPlatformInfo> PreviousPreviewPlatform = MoveTemp(PreviewPlatformBeforeQueue))
	{
		UE::MoviePipeline::PIEExecutor::Private::RestoreEditorPreviewPlatform(*PreviousPreviewPlatform);
	}
}

void UMoviePipelinePIEExecutor::StartPlaySession(const UMoviePipelineExecutorJob* InJob)
{
	const ULevelSequence* LevelSequence = Cast<ULevelSequence>(InJob->Sequence.TryLoad());

	// Start capturing logging messages
	ValidationMessageGatherer.StartGathering();

	FVector2D WindowSize = FVector2D(1280, 720);

	// Allow creating the PIE window at the size of the output to work around UMG scaling bugs when the main viewport is one resolution and then we re-render it at another.
	const UMoviePipelinePIEExecutorSettings* ExecutorSettings = GetDefault<UMoviePipelinePIEExecutorSettings>();
	if (ExecutorSettings->bResizePIEWindowToOutputResolution)
	{
		UMovieGraphConfig* GraphConfig = InJob->GetGraphPreset();
		if (InJob->IsUsingGraphConfiguration() && GraphConfig)
		{
			// Like the GameMode below, this isn't a perfect evaluation, and is further complicated by things like Adapt Output Resolution and Overscan
			// but it should work in the basic case.
			FMovieGraphTraversalContext TraversalContext;
			TraversalContext.Job = const_cast<UMoviePipelineExecutorJob*>(InJob);

			FString OutTraversalError;
			if (UMovieGraphEvaluatedConfig* EvaluatedGraph = GraphConfig->CreateFlattenedGraph(TraversalContext, OutTraversalError))
			{
				WindowSize = UMovieGraphBlueprintLibrary::GetOverscannedResolution(EvaluatedGraph);
			}
			else
			{
				UE_LOGF(LogMovieRenderPipeline, Warning, "Failed to evaluate graph to determine output resolution. Traversal error: %ls", *OutTraversalError);
			}
		}
		else if (InJob->IsUsingBasicConfiguration())
		{
			// Basic-mode jobs generate their graph later in DuplicateJobAndConfiguration().
			// Use the BasicConfig's output resolution directly for the PIE window size.
			if (const UMoviePipelineBasicConfig* BasicCfg = InJob->GetBasicConfig())
			{
				const FMovieGraphNamedResolution& Resolution = BasicCfg->OutputResolution;
				WindowSize = FVector2D(Resolution.Resolution.X, Resolution.Resolution.Y);
			}
		}
		else
		{
			UMoviePipelineOutputSetting* OutputSetting = Cast<UMoviePipelineOutputSetting>(InJob->GetConfiguration()->FindOrAddSettingByClass(UMoviePipelineOutputSetting::StaticClass()));
			WindowSize = FVector2D(OutputSetting->OutputResolution.X, OutputSetting->OutputResolution.Y);
		}
	}


	// Create a Slate window to hold our preview.
	TSharedRef<SWindow> CustomWindow = SNew(SWindow)
		.ClientSize(WindowSize)
		.AutoCenter(EAutoCenter::PrimaryWorkArea)
		.UseOSWindowBorder(true)
		.FocusWhenFirstShown(true)
		.ActivationPolicy(EWindowActivationPolicy::Never)
		.HasCloseButton(true)
		.SupportsMaximize(true)
		.SupportsMinimize(true)
		.SizingRule(ESizingRule::UserSized);

	CustomWindow->SetAcceptsInput(false);

	WeakCustomWindow = CustomWindow;
	FSlateApplication::Get().AddWindow(CustomWindow, !IsRenderingOffscreen());

	ClearInitializationScreen();
	InitializationScreen->Start(CustomWindow, IsRenderingOffscreen());

	// Initialize our own copy of the Editor Play settings which we will adjust defaults on.
	ULevelEditorPlaySettings* PlayInEditorSettings = NewObject<ULevelEditorPlaySettings>();
	PlayInEditorSettings->SetPlayNetMode(EPlayNetMode::PIE_Standalone);
	PlayInEditorSettings->SetPlayNumberOfClients(1);
	PlayInEditorSettings->bLaunchSeparateServer = false;
	PlayInEditorSettings->SetRunUnderOneProcess(true);
	PlayInEditorSettings->LastExecutedPlayModeType = EPlayModeType::PlayMode_InEditorFloating;
	PlayInEditorSettings->bUseNonRealtimeAudioDevice = true;

	FRequestPlaySessionParams Params;
	Params.EditorPlaySettings = PlayInEditorSettings;
	Params.CustomPIEWindow = CustomWindow;
	Params.GlobalMapOverride = InJob->Map.GetAssetPathString();
	// Don't allow the online subsystem to try and authenticate as it will delay PIE startup and no PIE world will exist when PostPIEStarted is called.
	Params.bAllowOnlineSubsystem = false;

	// Initialize the transient settings so that they will exist in time for the GameOverrides check.
	InJob->GetConfiguration()->InitializeTransientSettings();

	if (TSubclassOf<AGameModeBase> GameModeOverride = UMovieGraphGlobalGameOverridesNode::GetGameModeOverride(InJob))
	{
		Params.GameModeOverride = GameModeOverride;
	}

	bPreviousUseFixedTimeStep = FApp::UseFixedTimeStep();
	PreviousFixedTimeStepDelta = FApp::GetFixedDeltaTime();

	// Force the engine into fixed timestep mode. It's going to get overridden on the first frame by the movie pipeline,
	// and everything controlled by Sequencer will use the correct timestep for renders but non-controlled things (such
	// as pawns) use an uncontrolled DT on the first frame which lowers determinism.
	FApp::SetUseFixedTimeStep(true);
	FApp::SetFixedDeltaTime(InJob->GetConfiguration()->GetEffectiveFrameRate(LevelSequence).AsInterval());

	// Listen for PIE startup and cancellation since there is no way to pass delegates through the request.
	// OnPreEnd lets us distinguish cancellation of a pre-existing PIE session that is being replaced by this request.
	bIgnoreNextPIEStartupCancel = false;
	UE::Editor::PIE::OnPreEnd.AddUObject(this, &UMoviePipelinePIEExecutor::OnPIEPreEnd);
	UE::Editor::PIE::OnCancel.AddUObject(this, &UMoviePipelinePIEExecutor::OnPIEStartupCancelled);
	UE::Editor::PIE::OnPostStarted.AddUObject(this, &UMoviePipelinePIEExecutor::OnPIEStartupFinished);
	PIEStartupWatchdogHandle = FCoreDelegates::OnBeginFrame.AddUObject(this, &UMoviePipelinePIEExecutor::OnPIEStartupWatchdogTick);

	// Kick off an async request to start a play session. This won't happen until the next frame.
	GEditor->RequestPlaySession(Params);
}

void UMoviePipelinePIEExecutor::OnPIEStartupFinished(bool)
{
	// Immediately un-bind our delegates so that we don't catch all PIE startup requests in the future.
	UnbindPIEStartupDelegates();
	bIgnoreNextPIEStartupCancel = false;

	// Hack to find out the PIE world since it is not provided by the delegate.
	UWorld* ExecutingWorld = nullptr;
	
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::PIE)
		{
			ExecutingWorld = Context.World();
		}
	}
	
	if(!ExecutingWorld)
	{
		// This only happens if PIE startup fails and they've usually gotten a pop-up dialog already.
		FailPIEStartup(LOCTEXT("NoPIEWorldFailure", "Failed to find a PIE UWorld after OnPIEStartupFinished! See the log for why Play In Editor failed to start."));
		return;
	}

	// Only mark us as rendering once we've gotten the OnPIEStartupFinished call. If something were to interrupt PIE
	// startup (such as non-compiled blueprints) the queue would get stuck thinking it's rendering when it's not.
	bIsRendering = true;

	// A cancel that arrived during PIE startup had no pipeline to shut down, so honor it here instead of rendering the job.
	if (bIsCanceling || bIsCancelingCurrentJob)
	{
		UE_LOGF(LogMovieRenderPipeline, Log, "%ls was canceled while Play In Editor was starting. Ending the session without rendering job [%d/%d].",
			bIsCanceling ? TEXT("The queue") : TEXT("The current job"), CurrentPipelineIndex + 1, Queue ? Queue->GetJobs().Num() : 0);

		// Route through OnPIEEnded so the PIE session is torn down and editor state is restored before continuing.
		UE::Editor::PIE::OnEnd.AddUObject(this, &UMoviePipelinePIEExecutor::OnPIEEnded);
		GEditor->RequestEndPlayMap();
		return;
	}

	// Allow the user to have overridden which Pipeline is actually run. This is an unlikely scenario but allows
	// the user to create their own implementation while still re-using the rest of our UI and infrastructure.
	const UMovieRenderPipelineProjectSettings* ProjectSettings = GetDefault<UMovieRenderPipelineProjectSettings>();
	TSubclassOf<UMoviePipelineBase> PipelineClass = ProjectSettings->DefaultPipeline.TryLoadClass<UMoviePipelineBase>();
	if (!PipelineClass)
	{
		const FText FailureReason = LOCTEXT("PipelineClassLoadFailure", "Failed to load project specified MoviePipeline class type!");
		UE_LOGF(LogMovieRenderPipeline, Error, "%ls", *FailureReason.ToString());
		OnPipelineErrored(nullptr, true, FailureReason);

		// A project setting fails the same way for every job, so abort the queue rather than start and end PIE once per job.
		bIsCanceling = true;

		// Route through OnPIEEnded so the PIE session is torn down and editor state is restored before finishing.
		UE::Editor::PIE::OnEnd.AddUObject(this, &UMoviePipelinePIEExecutor::OnPIEEnded);
		GEditor->RequestEndPlayMap();
		return;
	}

	if (!Queue || !Queue->GetJobs().IsValidIndex(CurrentPipelineIndex))
	{
		const FText FailureReason = FText::Format(LOCTEXT("OutOfBoundsStartupFailure", "The job index is out of bounds while starting PIE render, did you modify the Queue while rendering was happening? Index: {0}, Length: {1}."),
			FText::AsNumber(CurrentPipelineIndex), FText::AsNumber(Queue ? Queue->GetJobs().Num() : 0));
		UE_LOGF(LogMovieRenderPipeline, Error, "%ls", *FailureReason.ToString());
		OnPipelineErrored(nullptr, true, FailureReason);

		// Route through OnPIEEnded so fixed timestep/log gathering/editor state are restored.
		UE::Editor::PIE::OnEnd.AddUObject(this, &UMoviePipelinePIEExecutor::OnPIEEnded);
		GEditor->RequestEndPlayMap();
		return;
	}

	// Ensure the pipeline class we're using is compatible with the job's configuration type
	UMoviePipelineExecutorJob* CurrentJob = Queue->GetJobs()[CurrentPipelineIndex];

	const bool bNeedsGraphPipeline = CurrentJob->IsUsingGraphConfiguration() || CurrentJob->IsUsingBasicConfiguration();
	if (bNeedsGraphPipeline && !PipelineClass->IsChildOf(UMovieGraphPipeline::StaticClass()))
	{
		UE_LOGF(LogMovieRenderPipeline, Log, "Using the default MovieGraphPipeline; the pipeline specified in Project Settings (%ls) is not compatible with graphs.", *PipelineClass->GetName());
		PipelineClass = UMovieGraphPipeline::StaticClass();
	}
	else if (!bNeedsGraphPipeline && !PipelineClass->IsChildOf(UMoviePipeline::StaticClass()))
	{
		UE_LOGF(LogMovieRenderPipeline, Log, "Using the default MoviePipeline; the pipeline specified in Project Settings (%ls) is not compatible with normal (non-graph) presets.", *PipelineClass->GetName());
		PipelineClass = UMoviePipeline::StaticClass();
	}

	// This Pipeline belongs to the world being created so that they have context for things they execute.
	ActiveMoviePipeline = NewObject<UMoviePipelineBase>(ExecutingWorld, PipelineClass, NAME_None, RF_Transient);
	bActivePipelineSucceeded = false;

	UMoviePipeline* PipelineAsLegacy = Cast<UMoviePipeline>(ActiveMoviePipeline);

	
	// We allow users to set a multi-frame delay before we actually run the Initialization function and start thinking.
	// This solves cases where there are engine systems that need to finish loading before we do anything.
	const UMoviePipelinePIEExecutorSettings* ExecutorSettings = GetDefault<UMoviePipelinePIEExecutorSettings>();

	// We tick each frame to update the Window Title, and kick off latent pipeline initialization.
	FCoreDelegates::OnBeginFrame.AddUObject(this, &UMoviePipelinePIEExecutor::OnTick);

	// Listen for when the pipeline thinks it has finished.
	ActiveMoviePipeline->OnMoviePipelineWorkFinished().AddUObject(this, &UMoviePipelinePIEExecutor::OnPIEMoviePipelineFinished);
	ActiveMoviePipeline->OnMoviePipelineShotWorkFinished().AddUObject(this, &UMoviePipelinePIEExecutor::OnJobShotFinished);
	if (PipelineAsLegacy)
	{

		PipelineAsLegacy->SetViewportInitArgs(ViewportInitArgs);
	}
	
	if (ExecutorSettings->InitialDelayFrameCount == 0)
	{
		InitializeActivePipeline(CurrentJob);
		RemainingInitializationFrames = -1;
	}
	else
	{
		RemainingInitializationFrames = ExecutorSettings->InitialDelayFrameCount;
	}
	
	// Listen for PIE shutdown in case the user hits escape to close it. 
	UE::Editor::PIE::OnEnd.AddUObject(this, &UMoviePipelinePIEExecutor::OnPIEEnded);
}

void UMoviePipelinePIEExecutor::OnPIEStartupCancelled()
{
	if (bIgnoreNextPIEStartupCancel)
	{
		// StartQueuedPlaySessionRequestImpl tears down an existing in-process PIE session before restoring
		// and starting our queued request. Consume the cancellation generated by that teardown.
		bIgnoreNextPIEStartupCancel = false;
		return;
	}

	// The editor cancels PIE startup for reasons that apply to every job (the user declined a startup prompt, or the
	// project can't enter PIE), so abort the queue rather than re-request PIE and re-prompt for each remaining job.
	bIsCanceling = true;

	const FText FailureReason = LOCTEXT("PIEStartupCancelled", "Play In Editor was canceled before Movie Pipeline initialization completed.");
	FailPIEStartup(FailureReason);
}

void UMoviePipelinePIEExecutor::OnPIEPreEnd(bool)
{
	// OnPreEnd can only reach us while our own request is still waiting for OnPostStarted, so this teardown
	// belongs to a pre-existing PIE session that the editor is closing to make room for our request.
	bIgnoreNextPIEStartupCancel = true;
}

void UMoviePipelinePIEExecutor::OnPIEStartupWatchdogTick()
{
	if (GEditor && GEditor->IsPlaySessionInProgress())
	{
		return;
	}

	const FText FailureReason = LOCTEXT("PIEStartupRequestLost",
		"Play In Editor startup ended before Movie Pipeline initialization could begin.");
	FailPIEStartup(FailureReason);
}

void UMoviePipelinePIEExecutor::OnTick()
{
	// Defensive: a misbehaving delegate listener (BP/Python) could in principle have cleared the
	// queue's jobs out from under us, so abort safely rather than crash on bad indexing.
	if (!Queue || !Queue->GetJobs().IsValidIndex(CurrentPipelineIndex))
	{
		const FText FailureReason = FText::Format(LOCTEXT("OutOfBoundsTickFailure", "The job index is out of bounds while ticking PIE render, did you modify the Queue while rendering was happening? Index: {0}, Length: {1}."),
			FText::AsNumber(CurrentPipelineIndex), FText::AsNumber(Queue ? Queue->GetJobs().Num() : 0));
		UE_LOGF(LogMovieRenderPipeline, Error, "%ls", *FailureReason.ToString());
		FCoreDelegates::OnBeginFrame.RemoveAll(this);
		OnPipelineErrored(nullptr, true, FailureReason);
		GEditor->RequestEndPlayMap();
		return;
	}

	UMoviePipelineExecutorJob* CurrentJob = Queue->GetJobs()[CurrentPipelineIndex];

	if (RemainingInitializationFrames >= 0)
	{
		if (RemainingInitializationFrames == 0)
		{
			InitializeActivePipeline(CurrentJob);
		}

		RemainingInitializationFrames--;
	}
	
	if (RemainingInitializationFrames <= 0)
	{
		CurrentJob->SetStatusProgress(GetCompletionPercentageFromActivePipeline());
	}
	
	FText WindowTitle = GetWindowTitle();
	TSharedPtr<SWindow> CustomWindow = WeakCustomWindow.Pin();
	if (CustomWindow)
	{
		CustomWindow->SetTitle(WindowTitle);
	}
}

void UMoviePipelinePIEExecutor::OnPIEMoviePipelineFinished(FMoviePipelineOutputData InOutputData)
{
	bActivePipelineSucceeded = InOutputData.bSuccess;

	if (!InOutputData.bSuccess)
	{
		// We do the cast to UMoviePipeline (which will return nullptr during a graph render) because the functions
		// all take a pointer, but it's never actually used, and you can only have one pipeline at once so the API
		// doesn't really need to pass back the pointer to a soon-to-be-destroyed object.
		OnPipelineErrored(Cast<UMoviePipeline>(InOutputData.Pipeline), true, FText());
	}

	// Unsubscribe to the EndPIE event so we don't think the user canceled it.
	FCoreDelegates::OnBeginFrame.RemoveAll(this);

	// Reset progress for UI (regardless of success). Guard against the queue having been mutated
	// by listeners notified above (e.g., via OnPipelineErrored) before indexing back into it.
	if (Queue && Queue->GetJobs().IsValidIndex(CurrentPipelineIndex))
	{
		Queue->GetJobs()[CurrentPipelineIndex]->SetStatusProgress(0.0f);
	}

	if (ActiveMoviePipeline)
	{
		// Unsubscribe in the event that it gets called twice we don't have issues.
		ActiveMoviePipeline->OnMoviePipelineWorkFinished().RemoveAll(this);
	}

	// The End Play will happen on the next frame.
	GEditor->RequestEndPlayMap();
}

void UMoviePipelinePIEExecutor::OnJobShotFinished(FMoviePipelineOutputData InOutputData)
{
	// Just re-broadcast the delegate to our listeners.
	OnIndividualShotWorkFinishedDelegateNative.Broadcast(InOutputData);
	OnIndividualShotWorkFinishedDelegate.Broadcast(InOutputData);
}

void UMoviePipelinePIEExecutor::BeginDestroy()
{
	UnbindAllPIEDelegates();
	ClearInitializationScreen();

	// Ensure we're no longer gathering, otherwise it tries to call a callback on the now dead uobject.
	ValidationMessageGatherer.StopGathering();

	// An executor destroyed mid-render (during the shader wait, for example) never reaches OnExecutorFinishedImpl. Restore on
	// the next tick: changing the preview platform flushes async loading, which garbage collection doesn't allow.
	if (PreviewPlatformBeforeQueue)
	{
		FTSTicker::GetCoreTicker().AddTicker(TEXT("MoviePipelineRestorePreviewPlatform"), 0.f,
			[PreviousPreviewPlatform = *PreviewPlatformBeforeQueue](float)
			{
				UE::MoviePipeline::PIEExecutor::Private::RestoreEditorPreviewPlatform(PreviousPreviewPlatform);
				return false;
			});
		PreviewPlatformBeforeQueue.Reset();
	}

	Super::BeginDestroy();
}

void UMoviePipelinePIEExecutor::OnExecutorFinishedImpl()
{
	UnbindAllPIEDelegates();
	ClearInitializationScreen();
	RestorePreviewPlatform();

	Super::OnExecutorFinishedImpl();

	const UMovieRenderGraphEditorSettings* EditorSettings = GetDefault<UMovieRenderGraphEditorSettings>();

	// Now that the queue has finished, play the rendered frames in an external application, open the output directory,
	// or do nothing.
	if (GetPostRenderAction() == EMoviePipelinePostRenderActionType::PlayRenderOutput)
	{
		FMoviePipelinePostRenderFileDisplayProcessor PostRenderFileDisplayProcessor(EditorSettings->PostRenderSettings);

		for (const FMoviePipelineOutputData& OutputData : AllJobOutputData)
		{
			PostRenderFileDisplayProcessor.AddFiles(OutputData);
		}
		
		PostRenderFileDisplayProcessor.OpenFiles();
	}
	else if (GetPostRenderAction() == EMoviePipelinePostRenderActionType::OpenOutputDirectory)
	{
		while (!ResolvedOutputDirectories.IsEmpty())
		{
			const FString ResolvedOutputDirectory = ResolvedOutputDirectories[0];
			ResolvedOutputDirectories.RemoveAt(0);

			if (!ResolvedOutputDirectory.IsEmpty())
			{
				// The directory might not exist yet. Create it (if needed) so ExploreFolder() can open it.
				IFileManager::Get().MakeDirectory(*ResolvedOutputDirectory, true);

				FPlatformProcess::ExploreFolder(*ResolvedOutputDirectory);
			}

			// Depending on the settings, we might only need to open one directory.
			if (EditorSettings->PostRenderSettings.DirectoryOpenBehavior == EMovieGraphDirectoryOpenBehavior::OpenDirectoryForFirstJob)
			{
				break;
			}
		}
	}

	// Reset all cached data tracking rendered output
	ResolvedOutputDirectories.Empty();
	AllJobOutputData.Empty();

	// One dialog for the whole queue, after listeners have been notified, rather than one modal per failed job.
	if (!PrePIEFailureReasons.IsEmpty() && !IsRenderingOffscreen())
	{
		const FText FailureDialogText = FText::Format(LOCTEXT("PrePIEFailureDialog", "The following jobs could not be rendered:\n\n{0}"),
			FText::Join(FText::FromString(TEXT("\n")), PrePIEFailureReasons));
		FMessageDialog::Open(EAppMsgType::Ok, FailureDialogText);
	}
	PrePIEFailureReasons.Empty();
}

bool UMoviePipelinePIEExecutor::GetSupportsPostRenderActions_Implementation()
{
	return true;
}

void UMoviePipelinePIEExecutor::OnPIEEnded(bool)
{
	// OnEnd is broadcast before EndPlayMap cancels its now-obsolete play-session request. Unbind OnCancel
	// here so that normal teardown cannot be mistaken for a startup cancellation.
	UnbindAllPIEDelegates();
	ClearInitializationScreen();

	CachedOutputDataParams = FMoviePipelineOutputData();

	// Only call Shutdown if the pipeline hasn't been finished.
	if (ActiveMoviePipeline && ActiveMoviePipeline->GetPipelineState() != EMovieRenderPipelineState::Finished)
	{
		UE_LOGF(LogMovieRenderPipeline, Log, "PIE Ended while Movie Pipeline was still active. Stalling to do full shutdown.");

		// This will flush any outstanding work on the movie pipeline (file writes) immediately
		ActiveMoviePipeline->Shutdown(true);
		UE_LOGF(LogMovieRenderPipeline, Log, "MoviePipelinePIEExecutor: Stalling finished, pipeline has shut down.");
	}

	// Cache off the output data so we can use it in DelayedFinishNotification, at which point ActiveMoviePipeline is null.	
	if (UMoviePipeline* PipelineAsLegacy = Cast<UMoviePipeline>(ActiveMoviePipeline))
	{
		CachedOutputDataParams = PipelineAsLegacy->GetOutputDataParams();
	}
	else if (UMovieGraphPipeline* GraphPipeline = Cast<UMovieGraphPipeline>(ActiveMoviePipeline))
	{
		// We only set GraphData for the graph pipeline
		CachedOutputDataParams.GraphData = GraphPipeline->GetGeneratedOutputData();
		CachedOutputDataParams.bSuccess = bActivePipelineSucceeded;

		// The graph pipeline renders a duplicate of the job, so report the queue's job that listeners know about.
		if (Queue && Queue->GetJobs().IsValidIndex(CurrentPipelineIndex))
		{
			CachedOutputDataParams.Job = Queue->GetJobs()[CurrentPipelineIndex];
		}
	}
	else if (Queue && Queue->GetJobs().IsValidIndex(CurrentPipelineIndex))
	{
		// PIE ended before a pipeline was created (startup failure), so report which job failed.
		CachedOutputDataParams.Job = Queue->GetJobs()[CurrentPipelineIndex];
	}

	// We need to null out this reference this frame, otherwise we try to hold onto a PIE
	// object after PIE finishes which causes a GC leak.
	ActiveMoviePipeline = nullptr;

	// Delay for one frame so that PIE can finish shut down. It's not a huge fan of us starting up on the same frame.
	GEditor->GetTimerManager()->SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &UMoviePipelinePIEExecutor::DelayedFinishNotification));

	RestoreEditorState();
}

void UMoviePipelinePIEExecutor::DelayedFinishNotification()
{
	// Get the params for the job (including output info) from the cache. ActiveMoviePipeline is null already.
	OnIndividualJobFinishedImpl(CachedOutputDataParams);
	
	// Now that another frame has passed and we should be OK to start another PIE session, notify our owner.
	OnIndividualPipelineFinished(nullptr);
}

void UMoviePipelinePIEExecutor::OnIndividualJobStartedImpl(UMoviePipelineExecutorJob* InJob)
{
	// Broadcast to both Native and Python/BP
	OnIndividualJobStartedDelegateNative.Broadcast(InJob);
	OnIndividualJobStartedDelegate.Broadcast(InJob);

	// By the time the job finishes, it will have most likely been garbage collected (at least when using the graph, since jobs that use the graph
	// are duplicated). Instead of caching the resolved output directories when the job finishes, cache it when starting while the job is still valid.
	ResolvedOutputDirectories.AddUnique(UMoviePipelineEditorBlueprintLibrary::ResolveOutputDirectoryFromJob(InJob));
}

void UMoviePipelinePIEExecutor::OnIndividualJobFinishedImpl(FMoviePipelineOutputData InOutputData)
{
	// Broadcast to both Native and Python/BP
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	OnIndividualJobFinishedDelegateNative.Broadcast(InOutputData.Job, InOutputData.bSuccess);
	OnIndividualJobFinishedDelegate.Broadcast(InOutputData.Job, InOutputData.bSuccess);
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	OnIndividualJobWorkFinishedDelegateNative.Broadcast(InOutputData);
	OnIndividualJobWorkFinishedDelegate.Broadcast(InOutputData);

	// Null out the pipeline and job pointers in the output data before caching (so they are GC'd correctly after the pipeline finishes)
	InOutputData.Pipeline = nullptr;
	InOutputData.Job = nullptr;
	AllJobOutputData.Add(InOutputData);
}

#undef LOCTEXT_NAMESPACE // "MoviePipelinePIEExecutor"

