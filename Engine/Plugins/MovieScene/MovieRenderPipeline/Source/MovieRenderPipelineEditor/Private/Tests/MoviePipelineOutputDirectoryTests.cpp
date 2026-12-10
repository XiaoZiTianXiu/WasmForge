// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Graph/MovieGraphBlueprintLibrary.h"
#include "Graph/MovieGraphFilenameResolveParams.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "MoviePipelineBasicConfig.h"
#include "MoviePipelineEditorBlueprintLibrary.h"
#include "MoviePipelineQueue.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::MovieRenderPipelineEditor::Private::Tests
{
namespace
{
FString NormalizeDirectory(FString InPath)
{
	FPaths::NormalizeDirectoryName(InPath);
	return InPath;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBasicConfigResolveOutputDirectoryTest, "VirtualProduction.MovieGraph.BasicConfig.ResolveOutputDirectory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBasicConfigResolveOutputDirectoryTest::RunTest(const FString& Parameters)
{
	// Version resolution scans the output directory on disk, so each run gets its own empty root.
	const FString TestRoot = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("MoviePipelineOutputDirectoryTests"), FGuid::NewGuid().ToString())) + TEXT("/");
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*TestRoot, /*RequireExists*/ false, /*Tree*/ true);
	};

	FText ResolveError;
	TestTrue(TEXT("Null job resolves to an empty path"), UMoviePipelineEditorBlueprintLibrary::TryResolveOutputDirectoryFromJob(nullptr, ResolveError).IsEmpty());
	TestFalse(TEXT("Null job reports a reason"), ResolveError.IsEmpty());

	const TStrongObjectPtr<UMoviePipelineExecutorJob> Job(NewObject<UMoviePipelineExecutorJob>(GetTransientPackage()));
	UMoviePipelineBasicConfig* BasicConfig = Job->SetupBasicConfiguration();
	if (!TestNotNull(TEXT("Basic config was set up"), BasicConfig))
	{
		return false;
	}

	// A user's saved default Basic config may change these, so set them explicitly.
	BasicConfig->FileNameFormat = TEXT("{sequence_name}.{frame_number}");
	BasicConfig->EnabledOutputTypes.Reset();

	auto ResolveWithOutputDirectory = [this, &Job, BasicConfig](const FString& InOutputDirectory)
	{
		BasicConfig->OutputDirectory.Path = InOutputDirectory;

		FText Error;
		const FString Resolved = UMoviePipelineEditorBlueprintLibrary::TryResolveOutputDirectoryFromJob(Job.Get(), Error);
		if (!Error.IsEmpty())
		{
			AddError(FString::Printf(TEXT("Resolving '%s' failed: %s"), *InOutputDirectory, *Error.ToString()));
		}

		return NormalizeDirectory(Resolved);
	};

	const FString PlainDirectory = TestRoot + TEXT("Plain/");
	BasicConfig->OutputDirectory.Path = PlainDirectory;
	FString DisplayPath;
	TestTrue(TEXT("Display path is available for a Basic job"), UMoviePipelineEditorBlueprintLibrary::GetDisplayOutputPathFromJob(Job.Get(), DisplayPath));
	TestEqual(TEXT("Display path is the Basic config Output Directory"), DisplayPath, PlainDirectory);

	TestEqual(TEXT("Resolved path is the Basic config Output Directory"), ResolveWithOutputDirectory(PlainDirectory), NormalizeDirectory(PlainDirectory));
	TestTrue(TEXT("Resolving does not enforce invariants on the job's Basic config"), BasicConfig->EnabledOutputTypes.IsEmpty());

	TestEqual(TEXT("Shot name token trims to its parent directory"),
		ResolveWithOutputDirectory(TestRoot + TEXT("Renders/{shot_name}/Images/")), NormalizeDirectory(TestRoot + TEXT("Renders/")));
	TestEqual(TEXT("Camera name token trims to its parent directory"),
		ResolveWithOutputDirectory(TestRoot + TEXT("Cameras/{camera_name}/")), NormalizeDirectory(TestRoot + TEXT("Cameras/")));

	// The Basic config's file output node is on the render layer branch, so these also cover version lookup outside the Globals branch.
	const FString VersionedDirectory = TestRoot + TEXT("Versioned/{version}/");
	TestEqual(TEXT("Version with no existing output resolves to v001"),
		ResolveWithOutputDirectory(VersionedDirectory), NormalizeDirectory(TestRoot + TEXT("Versioned/v001")));

	IFileManager::Get().MakeDirectory(*(TestRoot + TEXT("Versioned/v003")), /*Tree*/ true);
	TestEqual(TEXT("Version resolves to the highest existing version"),
		ResolveWithOutputDirectory(VersionedDirectory), NormalizeDirectory(TestRoot + TEXT("Versioned/v003")));

	AddExpectedError(TEXT("Cannot resolve version number across branches without a valid evaluated graph."), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("Version lookup without an evaluated graph fails"),
		UMovieGraphBlueprintLibrary::ResolveVersionNumberForAllBranches(FMovieGraphFilenameResolveParams(), /*bGetNextVersion*/ false), static_cast<int32>(INDEX_NONE));

	return true;
}
}

#endif // WITH_DEV_AUTOMATION_TESTS
