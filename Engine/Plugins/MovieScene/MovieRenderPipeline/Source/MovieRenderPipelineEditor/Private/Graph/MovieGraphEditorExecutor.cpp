// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphEditorExecutor.h"

#include "CoreGlobals.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/MovieRenderGraphEditorSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "MoviePipelineEditorBlueprintLibrary.h"
#include "MoviePipelinePostRenderFileDisplayProcessor.h"
#include "MoviePipelineQueue.h"
#include "MovieRenderPipelineEditorUtils.h"
#include "Styling/CoreStyle.h"
#include "Templates/UnrealTemplate.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphEditorExecutor)

#define LOCTEXT_NAMESPACE "MovieGraphEditorExecutor"

void UMovieGraphEditorExecutor::Configure(const FMovieGraphEditorRenderSettings& InSettings)
{
	Settings = InSettings;
}

void UMovieGraphEditorExecutor::Start(const UMoviePipelineExecutorJob* InJob)
{
	// A caller may start the render inside its own transaction (an editor scripting or AI tool call, for example). Undoing
	// that transaction must not revert or delete the objects the render is still using.
	TGuardValue<ITransaction*> SuppressTransaction(GUndo, nullptr);

	UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;

	// The queue owns the mutable job that the pipeline and traversal context need; InJob is the same object.
	UMoviePipelineExecutorJob* Job = Queue->GetJobs()[CurrentPipelineIndex];
	check(Job == InJob);

	FText Error;
	if (!GIsEditor || IsRunningCommandlet() || !EditorWorld || !FApp::CanEverRender())
	{
		Error = LOCTEXT("EditorRendererRequired", "Editor World (no PIE) requires the editor with a renderer.");
	}
	else if (GEditor->PlayWorld || GEditor->GetPlaySessionRequest().IsSet())
	{
		Error = LOCTEXT("PlaySessionActive", "Editor World (no PIE) cannot render while a PIE or Simulate session is running or about to start.");
	}
	else if (!InJob->IsUsingGraphConfiguration())
	{
		Error = LOCTEXT("GraphRequired", "The editor-world executor requires a Movie Render Graph configuration.");
	}
	else
	{
		FMovieGraphTraversalContext Context;
		Context.Job = Job;
		Context.RootGraph = Job->GetGraphPreset();
		FString FlattenError;
		UMovieGraphEvaluatedConfig* Config = Context.RootGraph->CreateFlattenedGraph(Context, FlattenError);
		UMovieGraphEditorDataSource::ValidateGraph(Config, Error);
		if (Error.IsEmpty() && Settings.bEvaluateSequence)
		{
			UMovieGraphEditorDataSource::ValidateSequence(Settings.SourceSequence.Get(), Error);
		}
	}

	if (!Error.IsEmpty())
	{
		OnExecutorErroredImpl(nullptr, true, Error);
		UE::MovieRenderPipelineEditor::Private::ReportError(Error);
		OnExecutorFinishedImpl();
		return;
	}

	bIsRendering = true;
	bIsCanceling = false;
	FCoreDelegates::OnBeginFrame.AddUObject(this, &UMovieGraphEditorExecutor::UpdateProgress);
	FCoreDelegates::OnEnginePreExit.AddUObject(this, &UMovieGraphEditorExecutor::OnEnginePreExit);

	// The data source must be outered to the pipeline and configured before Initialize first uses it.
	UMovieGraphPipeline* Pipeline = NewObject<UMovieGraphPipeline>(EditorWorld);
	ActiveMoviePipeline = Pipeline;
	DataSource = NewObject<UMovieGraphEditorDataSource>(Pipeline);
	DataSource->Configure(Settings);
	Pipeline->OnMoviePipelineWorkFinished().AddUObject(this, &UMovieGraphEditorExecutor::OnRenderFinished);

	FMovieGraphInitConfig InitConfig;
	InitConfig.DataSourceInstance = DataSource;
	InitConfig.bRenderEditorWorld = true;
	Pipeline->Initialize(Job, InitConfig);

	// A failed Initialize shuts down synchronously, which runs OnRenderFinished and finishes this executor.
	if (!bIsRendering)
	{
		return;
	}

	// Created after Initialize: the capture session disables every top-level window that exists when it starts, and this
	// one must stay usable.
	const TWeakObjectPtr<UMovieGraphEditorExecutor> WeakThis(this);
	ProgressWindow = SNew(SWindow)
		.Title(LOCTEXT("CaptureTitle", "Quick Render - Editor World (no PIE)"))
		.ClientSize(FVector2D(520.f, 130.f))
		.SupportsMinimize(false)
		.SupportsMaximize(false)
		.HasCloseButton(false)
		[
			SNew(SBox).Padding(16.f)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.f, 0.f, 0.f, 10.f)
				[
					SNew(STextBlock)
					.Text_Lambda([WeakThis]()
					{
						const UMovieGraphEditorExecutor* Executor = WeakThis.Get();
						return Executor ? Executor->GetWarmUpText() : FText::GetEmpty();
					})
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					SNew(SBox)
					.WidthOverride(180.f)
					.HeightOverride(44.f)
					[
						SNew(SButton)
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Center)
						.OnClicked_Lambda([WeakThis]()
						{
							if (UMovieGraphEditorExecutor* Executor = WeakThis.Get())
							{
								Executor->CancelAllJobs();
							}

							return FReply::Handled();
						})
						[
							SNew(STextBlock)
							.Text(LOCTEXT("CancelCapture", "Cancel Render"))
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
						]
					]
				]
			]
		];
	FSlateApplication::Get().AddWindow(ProgressWindow.ToSharedRef());
}

void UMovieGraphEditorExecutor::UpdateProgress()
{
	// A pending scripted PIE request must not replace the world while it is being captured.
	if (DataSource && ActiveMoviePipeline && ActiveMoviePipeline->GetPipelineState() == EMovieRenderPipelineState::ProducingFrames && GEditor->GetPlaySessionRequest().IsSet())
	{
		GEditor->CancelRequestPlaySession();
	}

	if (ProgressWindow)
	{
		ProgressWindow->SetTitle(GetWindowTitle());
	}
}

FText UMovieGraphEditorExecutor::GetWarmUpText() const
{
	const UMovieGraphPipeline* Pipeline = Cast<UMovieGraphPipeline>(ActiveMoviePipeline);
	if (!Pipeline || !Pipeline->GetActiveShotList().IsValidIndex(Pipeline->GetCurrentShotIndex()))
	{
		return FText::GetEmpty();
	}

	const FMoviePipelineCameraCutInfo& ShotInfo = Pipeline->GetActiveShotList()[Pipeline->GetCurrentShotIndex()]->ShotInfo;
	if (ShotInfo.State != EMovieRenderShotState::WarmingUp)
	{
		return FText::GetEmpty();
	}

	const int32 Total = ShotInfo.WorkMetrics.TotalEngineWarmUpFrameCount;
	const int32 Current = FMath::Clamp(Total - ShotInfo.NumEngineWarmUpFramesRemaining + 1, 1, Total);
	return FText::Format(LOCTEXT("WarmUpProgress", "Warming up: frame {0} of {1}"), Current, Total);
}

void UMovieGraphEditorExecutor::CancelCurrentJob_Implementation()
{
	if (ActiveMoviePipeline)
	{
		ActiveMoviePipeline->RequestShutdown(true);
	}
}

void UMovieGraphEditorExecutor::CancelAllJobs_Implementation()
{
	bIsCanceling = true;
	CancelCurrentJob_Implementation();
}

void UMovieGraphEditorExecutor::OnEnginePreExit()
{
	bIsCanceling = true;
	if (ActiveMoviePipeline)
	{
		ActiveMoviePipeline->Shutdown(true);
	}
}

void UMovieGraphEditorExecutor::OnRenderFinished(FMoviePipelineOutputData InOutputData)
{
	if (DataSource)
	{
		DataSource->RestoreCachedDataPostJob();
	}

	if (!InOutputData.bSuccess)
	{
		OnExecutorErroredImpl(nullptr, true, LOCTEXT("CaptureFailed", "Editor World render failed or was canceled. See the Movie Render Pipeline log for details."));
	}
	else if (GetPostRenderAction() == EMoviePipelinePostRenderActionType::PlayRenderOutput)
	{
		FMoviePipelinePostRenderFileDisplayProcessor Processor(GetDefault<UMovieRenderGraphEditorSettings>()->PostRenderSettings);
		Processor.AddFiles(InOutputData);
		Processor.OpenFiles();
	}
	else if (GetPostRenderAction() == EMoviePipelinePostRenderActionType::OpenOutputDirectory)
	{
		const FString Directory = UMoviePipelineEditorBlueprintLibrary::ResolveOutputDirectoryFromJob(InOutputData.Job);
		if (!Directory.IsEmpty())
		{
			IFileManager::Get().MakeDirectory(*Directory, true);
			FPlatformProcess::ExploreFolder(*Directory);
		}
	}

	ActiveMoviePipeline = nullptr;
	DataSource = nullptr;
	OnIndividualPipelineFinished(nullptr);
}

void UMovieGraphEditorExecutor::OnExecutorFinishedImpl()
{
	FCoreDelegates::OnBeginFrame.RemoveAll(this);
	FCoreDelegates::OnEnginePreExit.RemoveAll(this);
	if (ProgressWindow)
	{
		ProgressWindow->RequestDestroyWindow();
		ProgressWindow.Reset();
	}

	Super::OnExecutorFinishedImpl();
}

bool UMovieGraphEditorExecutor::GetSupportsPostRenderActions_Implementation()
{
	return true;
}

#undef LOCTEXT_NAMESPACE

