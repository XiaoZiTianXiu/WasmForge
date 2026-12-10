// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "MoviePipelineCommandLineUtils.h"

#include "Graph/MovieGraphConfig.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "MoviePipelinePrimaryConfig.h"
#include "MoviePipelineQueue.h"
#include "MovieRenderPipelineCoreModule.h"
#include "UObject/Package.h"

namespace MoviePipeline::CommandLine::Tests
{
	static const FString SequenceAssetPath = TEXT("/Game/MoviePipelineCommandLineTest/Sequence.Sequence");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoviePipelineCommandLineGraphConfigTest, "VirtualProduction.MovieGraph.CommandLine.GraphConfig",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FMoviePipelineCommandLineGraphConfigTest::RunTest(const FString& Parameters)
{
	using namespace MoviePipeline::CommandLine::Tests;

	UMovieGraphConfig* GraphConfig = NewObject<UMovieGraphConfig>(GetTransientPackage());

	UMoviePipelineQueue* Queue = nullptr;
	const uint8 ReturnCode = MoviePipeline::CommandLine::CreateQueueFromConfigArgument(GraphConfig->GetPathName(), SequenceAssetPath, Queue);

	TestEqual(TEXT("A graph config is accepted"), ReturnCode, MoviePipelineErrorCodes::Success);
	if (!TestNotNull(TEXT("A queue is created for the graph config"), Queue) || !TestEqual(TEXT("The queue has one job"), Queue->GetJobs().Num(), 1))
	{
		return false;
	}

	const UMoviePipelineExecutorJob* Job = Queue->GetJobs()[0];
	TestTrue(TEXT("The job uses graph configuration"), Job->IsUsingGraphConfiguration());
	TestTrue(TEXT("The job uses the specified graph"), Job->GetGraphPreset() == GraphConfig);
	TestTrue(TEXT("The job renders the specified sequence"), Job->Sequence == FSoftObjectPath(SequenceAssetPath));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoviePipelineCommandLinePrimaryConfigTest, "VirtualProduction.MovieGraph.CommandLine.PrimaryConfig",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FMoviePipelineCommandLinePrimaryConfigTest::RunTest(const FString& Parameters)
{
	using namespace MoviePipeline::CommandLine::Tests;

	UMoviePipelinePrimaryConfig* PrimaryConfig = NewObject<UMoviePipelinePrimaryConfig>(GetTransientPackage());

	UMoviePipelineQueue* Queue = nullptr;
	const uint8 ReturnCode = MoviePipeline::CommandLine::CreateQueueFromConfigArgument(PrimaryConfig->GetPathName(), SequenceAssetPath, Queue);

	TestEqual(TEXT("A primary config is accepted"), ReturnCode, MoviePipelineErrorCodes::Success);
	if (!TestNotNull(TEXT("A queue is created for the primary config"), Queue) || !TestEqual(TEXT("The queue has one job"), Queue->GetJobs().Num(), 1))
	{
		return false;
	}

	const UMoviePipelineExecutorJob* Job = Queue->GetJobs()[0];
	TestTrue(TEXT("The job uses preset configuration"), Job->GetConfigMode() == EMoviePipelineConfigMode::Preset);
	TestTrue(TEXT("The job renders the specified sequence"), Job->Sequence == FSoftObjectPath(SequenceAssetPath));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoviePipelineCommandLineQueueTest, "VirtualProduction.MovieGraph.CommandLine.Queue",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FMoviePipelineCommandLineQueueTest::RunTest(const FString& Parameters)
{
	UMoviePipelineQueue* SourceQueue = NewObject<UMoviePipelineQueue>(GetTransientPackage());

	UMoviePipelineQueue* Queue = nullptr;
	const uint8 ReturnCode = MoviePipeline::CommandLine::CreateQueueFromConfigArgument(SourceQueue->GetPathName(), FString(), Queue);

	TestEqual(TEXT("A queue asset is accepted without a sequence"), ReturnCode, MoviePipelineErrorCodes::Success);
	TestTrue(TEXT("The queue asset is used as-is"), Queue == SourceQueue);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoviePipelineCommandLineUnsupportedAssetTest, "VirtualProduction.MovieGraph.CommandLine.UnsupportedAsset",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FMoviePipelineCommandLineUnsupportedAssetTest::RunTest(const FString& Parameters)
{
	using namespace MoviePipeline::CommandLine::Tests;

	ULevelSequence* NotAConfig = NewObject<ULevelSequence>(GetTransientPackage());

	AddExpectedErrorPlain(TEXT("which cannot be rendered"));

	UMoviePipelineQueue* Queue = nullptr;
	const uint8 ReturnCode = MoviePipeline::CommandLine::CreateQueueFromConfigArgument(NotAConfig->GetPathName(), SequenceAssetPath, Queue);

	TestEqual(TEXT("An unsupported asset type is rejected"), ReturnCode, MoviePipelineErrorCodes::NoConfig);
	TestNull(TEXT("No queue is created for an unsupported asset type"), Queue);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoviePipelineCommandLineMissingAssetTest, "VirtualProduction.MovieGraph.CommandLine.MissingAsset",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FMoviePipelineCommandLineMissingAssetTest::RunTest(const FString& Parameters)
{
	using namespace MoviePipeline::CommandLine::Tests;

	AddExpectedErrorPlain(TEXT("Failed to find Pipeline Configuration asset"));
	AddExpectedMessagePlain(TEXT("Failed to find object 'Object /Game/MoviePipelineCommandLineTest/DoesNotExist.DoesNotExist'"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);

	UMoviePipelineQueue* Queue = nullptr;
	const uint8 ReturnCode = MoviePipeline::CommandLine::CreateQueueFromConfigArgument(
		TEXT("/Game/MoviePipelineCommandLineTest/DoesNotExist.DoesNotExist"), SequenceAssetPath, Queue);

	TestEqual(TEXT("A missing asset is rejected"), ReturnCode, MoviePipelineErrorCodes::NoConfig);
	TestNull(TEXT("No queue is created for a missing asset"), Queue);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoviePipelineCommandLineMissingManifestTest, "VirtualProduction.MovieGraph.CommandLine.MissingManifest",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FMoviePipelineCommandLineMissingManifestTest::RunTest(const FString& Parameters)
{
	using namespace MoviePipeline::CommandLine::Tests;

	AddExpectedErrorPlain(TEXT("Could not parse text asset package"));
	AddExpectedMessagePlain(TEXT("/Engine/MovieRenderPipeline/Editor/QueueManifest"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);

	UMoviePipelineQueue* Queue = nullptr;
	const uint8 ReturnCode = MoviePipeline::CommandLine::CreateQueueFromConfigArgument(
		TEXT("MoviePipelineCommandLineTest/DoesNotExist.utxt"), SequenceAssetPath, Queue);

	TestEqual(TEXT("A missing manifest is rejected"), ReturnCode, MoviePipelineErrorCodes::NoConfig);
	TestNull(TEXT("No queue is created for a missing manifest"), Queue);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
