// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieRenderPipelineEditorUtils.h"

#include "Editor.h"
#include "Internationalization/Text.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/MessageDialog.h"
#include "MoviePipelineQueueSubsystem.h"
#include "MoviePipelineTelemetry.h"
#include "MovieRenderPipelineCoreModule.h"
#include "MovieRenderPipelineSettings.h"
#include "UObject/Stack.h"

namespace UE::MovieRenderPipelineEditor::Private
{
	bool PerformLocalRender()
	{
		if (!CanPerformLocalRender())
		{
			return false;
		}
		
		UMoviePipelineQueueSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMoviePipelineQueueSubsystem>();
		check(Subsystem);

		const UMovieRenderPipelineProjectSettings* ProjectSettings = GetDefault<UMovieRenderPipelineProjectSettings>();
		
		const TSubclassOf<UMoviePipelineExecutorBase> ExecutorClass = ProjectSettings->DefaultLocalExecutor.TryLoadClass<UMoviePipelineExecutorBase>();
		check(ExecutorClass != nullptr);
		
		UMoviePipelineExecutorBase* Executor = Subsystem->RenderQueueWithExecutor(ExecutorClass);

		// If the executor encountered an error (like trying to use an unsaved map), then the executor may be null at this point.
		if (!IsValid(Executor))
		{
			return false;
		}

		// Tell the executor to run the post-render action. Some executors may not support this.
		const UMoviePipelineQueueProjectSettings* QueueProjectSettings = GetDefault<UMoviePipelineQueueProjectSettings>();
		Executor->SetPostRenderAction(QueueProjectSettings->PostRenderActionType);

		constexpr bool bIsLocal = true;
		FMoviePipelineTelemetry::SendRendersRequestedTelemetry(bIsLocal, Subsystem->GetQueue()->GetJobs());

		return true;
	}

	bool CanPerformLocalRender()
	{
		const UMoviePipelineQueueSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMoviePipelineQueueSubsystem>();
		check(Subsystem);

		const UMovieRenderPipelineProjectSettings* ProjectSettings = GetDefault<UMovieRenderPipelineProjectSettings>();
		const bool bHasExecutor = ProjectSettings->DefaultLocalExecutor.TryLoadClass<UMoviePipelineExecutorBase>() != nullptr;
		const bool bNotRendering = !Subsystem->IsRendering();

		bool bAtLeastOneJobAvailable = false;
		for (const UMoviePipelineExecutorJob* Job : Subsystem->GetQueue()->GetJobs())
		{
			if (!Job->IsConsumed() && Job->IsEnabled())
			{
				bAtLeastOneJobAvailable = true;
				break;
			}
		}

		const bool bWorldIsActive = GEditor->IsPlaySessionInProgress();
		
		return bHasExecutor && bNotRendering && bAtLeastOneJobAvailable && !bWorldIsActive;
	}

	void ReportError(const FText& InError)
	{
		UE_LOGF(LogMovieRenderPipeline, Error, "%ls", *InError.ToString());
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(InError.ToString());
		}
		else
		{
			FMessageDialog::Open(EAppMsgType::Ok, InError);
		}
	}
}
