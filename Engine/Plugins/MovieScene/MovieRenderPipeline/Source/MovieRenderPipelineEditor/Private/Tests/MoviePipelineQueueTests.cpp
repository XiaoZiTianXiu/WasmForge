// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieGraphEditorTestUtilities.h"

#include "MoviePipelineQueue.h"

#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

namespace UE::MovieGraph::Private::Tests
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoviePipelineQueueJobIndexTest, "VirtualProduction.MoviePipelineQueue.JobIndexTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FMoviePipelineQueueJobIndexTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);

		UMoviePipelineQueue* Queue = NewObject<UMoviePipelineQueue>(GetTransientPackage());
		UMoviePipelineQueue* OtherQueue = NewObject<UMoviePipelineQueue>(GetTransientPackage());

		UMoviePipelineExecutorJob* JobA = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
		UMoviePipelineExecutorJob* JobB = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
		UMoviePipelineExecutorJob* JobC = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
		UMoviePipelineExecutorJob* OtherQueueJob = OtherQueue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());

		using FJobs = TArray<UMoviePipelineExecutorJob*>;

		TestEqual(TEXT("GetJobIndex returns the first job's index"), Queue->GetJobIndex(JobA), 0);
		TestEqual(TEXT("GetJobIndex returns the last job's index"), Queue->GetJobIndex(JobC), 2);

		// Index is an insertion point in the job list from before the move
		Queue->SetJobIndex(JobA, 2);
		TestTrue(TEXT("Moving a job forward places it before the job at Index"), Queue->GetJobs() == FJobs{ JobB, JobA, JobC });
		TestEqual(TEXT("GetJobIndex reflects the move"), Queue->GetJobIndex(JobA), 1);

		Queue->SetJobIndex(JobB, Queue->GetJobs().Num());
		TestTrue(TEXT("Index GetJobs().Num() moves the job to the end"), Queue->GetJobs() == FJobs{ JobA, JobC, JobB });

		Queue->SetJobIndex(JobB, 0);
		TestTrue(TEXT("Moving a job back places it at Index"), Queue->GetJobs() == FJobs{ JobB, JobA, JobC });

		// Invalid input changes nothing. Outside of a script call RaiseScriptError is a no-op, so only the outcome is checked here.
		TestEqual(TEXT("GetJobIndex of a null job is INDEX_NONE"), Queue->GetJobIndex(nullptr), static_cast<int32>(INDEX_NONE));
		TestEqual(TEXT("GetJobIndex of a job in another queue is INDEX_NONE"), Queue->GetJobIndex(OtherQueueJob), static_cast<int32>(INDEX_NONE));

		Queue->SetJobIndex(nullptr, 0);
		Queue->SetJobIndex(OtherQueueJob, 0);
		Queue->SetJobIndex(JobA, -1);
		Queue->SetJobIndex(JobA, Queue->GetJobs().Num() + 1);
		TestTrue(TEXT("SetJobIndex with invalid input leaves the queue alone"), Queue->GetJobs() == FJobs{ JobB, JobA, JobC });
		TestTrue(TEXT("SetJobIndex with invalid input leaves the other queue alone"), OtherQueue->GetJobs() == FJobs{ OtherQueueJob });

		return true;
	}
}
