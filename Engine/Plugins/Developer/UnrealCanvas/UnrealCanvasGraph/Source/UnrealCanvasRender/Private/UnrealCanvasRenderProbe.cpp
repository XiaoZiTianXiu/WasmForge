// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor.h"
#include "FileHelpers.h"
#include "Misc/PackageName.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "LevelSequence.h"
#include "UnrealCanvasRenderCommon.h"
#include "UnrealCanvasRenderModule.h"
#include "MovieScene.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if !UE_BUILD_SHIPPING

/**
 * Render a throwaway sequence through the real MRG pipeline and report the FILES that came out.
 *
 * The automation test beside this one asserts which output node each format splices, and deliberately
 * renders nothing -- that is the part this module decides. It cannot answer the question that actually
 * matters to someone who asked for an mp4: does an mp4 appear on disk. Those are different claims, and
 * the first passing has never implied the second: a node can be spliced correctly into a graph whose
 * encoder then refuses the pixel format, or writes to a path nobody reads back.
 *
 * A console command rather than a test, because it runs a PIE render: minutes, a real world, and a
 * failure mode (a wedged PIE executor) that has no place in a suite meant to run per build.
 */
namespace
{
	/** The smallest thing MRG will render: a few frames of an empty timeline against the editor world. */
	ULevelSequence* MakeThrowawaySequence(int32 Frames, int32 Fps)
	{
		ULevelSequence* Sequence = NewObject<ULevelSequence>(GetTransientPackage(), TEXT("UnrealCanvasRenderProbeSequence"));
		if (Sequence == nullptr)
		{
			return nullptr;
		}
		Sequence->Initialize();

		UMovieScene* MovieScene = Sequence->GetMovieScene();
		if (MovieScene == nullptr)
		{
			return nullptr;
		}

		MovieScene->SetDisplayRate(FFrameRate(Fps, 1));
		const FFrameRate Tick = MovieScene->GetTickResolution();
		const FFrameNumber End = (FFrameRate::TransformTime(FFrameTime(FFrameNumber(Frames)), FFrameRate(Fps, 1), Tick)).FloorToFrame();
		MovieScene->SetPlaybackRange(TRange<FFrameNumber>(FFrameNumber(0), End));
		return Sequence;
	}

	/**
	 * Create and save a blank level, so the probe can render on a project that has none.
	 *
	 * Needed because a fresh editor opens an UNTITLED level in /Temp/, which is a world MRG will accept
	 * a job against and then decline to render -- and "there is a world" is exactly the check that says
	 * yes on the one project that cannot render. Saving it is the point: the PIE executor loads the map
	 * by path, and a path under /Temp/ does not resolve.
	 */
	void MakeProbeMap(const TArray<FString>& Args)
	{
		const FString PackageName = Args.Num() > 0 ? Args[0] : TEXT("/Game/UnrealCanvasRenderProbeMap");

		UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(/*bSaveExistingMap*/ false);
		if (World == nullptr)
		{
			UE_LOGF(LogUnrealCanvasRender, Warning, "UnrealCanvas.Render.MakeProbeMap: could not create a map.");
			return;
		}

		/**
		 * Put geometry at several DEPTHS in it, which is the whole point of the map.
		 *
		 * An empty level renders a uniform depth pass, and normalising a uniform image changes nothing
		 * -- so a probe against an empty map produces byte-identical output whether the depth transform
		 * ran or not, and would have called the un-normalised case a pass. Cubes at 3 m, 10 m and 40 m
		 * span the range where 8-bit raw depth saturates (everything past ~2.55 m), so the difference
		 * is in the pixels rather than only in the log.
		 */
		if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			const float Distances[] = { 300.f, 1000.f, 4000.f };
			for (const float Distance : Distances)
			{
				if (AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(
					FVector(Distance, 0.f, 0.f), FRotator::ZeroRotator))
				{
					Actor->GetStaticMeshComponent()->SetStaticMesh(Cube);
					Actor->SetActorScale3D(FVector(Distance / 300.f));
				}
			}
		}

		const FString Filename = FPackageName::LongPackageNameToFilename(
			PackageName, FPackageName::GetMapPackageExtension());
		const bool bSaved = UEditorLoadingAndSavingUtils::SaveMap(World, PackageName);

		UE_LOGF(LogUnrealCanvasRender, Display, "UnrealCanvas.Render.MakeProbeMap: %ls -> %ls (%ls)",
			*PackageName, bSaved ? TEXT("saved") : TEXT("FAILED"), *Filename);
	}

	FAutoConsoleCommand MakeProbeMapCommand(
		TEXT("UnrealCanvas.Render.MakeProbeMap"),
		TEXT("Create and save a blank level so UnrealCanvas.Render.Probe has something to render. Arg: package path."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&MakeProbeMap));

	void RenderProbe(const TArray<FString>& Args)
	{
		using namespace UE::UnrealCanvasBridge::Render;

		if (GEditor == nullptr)
		{
			UE_LOGF(LogUnrealCanvasRender, Warning, "UnrealCanvas.Render.Probe: needs an editor.");
			return;
		}

		const FString Want = Args.Num() > 0 ? Args[0].ToLower() : TEXT("mp4");
		ESequenceRenderFormat Format = ESequenceRenderFormat::Mp4;
		if (Want == TEXT("tmv")) { Format = ESequenceRenderFormat::Tmv; }
		else if (Want == TEXT("png")) { Format = ESequenceRenderFormat::PngFrames; }

		const int32 Frames = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 8;

		// `viewport` exercises the camera-override path the render node's Viewport source uses: the same
		// one-frame sequence with the editor view baked into a spawnable camera.
		const bool bViewport = Args.ContainsByPredicate([](const FString& A)
		{
			return A.Equals(TEXT("viewport"), ESearchCase::IgnoreCase);
		});

		ULevelSequence* Sequence = MakeThrowawaySequence(bViewport ? 1 : Frames, /*Fps*/ 24);
		if (bViewport && Sequence != nullptr)
		{
			Sequence = BuildViewportCameraOverrideSequence(Sequence);
			if (Sequence == nullptr)
			{
				UE_LOGF(LogUnrealCanvasRender, Warning,
					"UnrealCanvas.Render.Probe: FAILED -- no perspective viewport to render from.");
				return;
			}
		}
		if (Sequence == nullptr)
		{
			UE_LOGF(LogUnrealCanvasRender, Warning, "UnrealCanvas.Render.Probe: could not build a sequence.");
			return;
		}

		UE_LOGF(LogUnrealCanvasRender, Display,
			"UnrealCanvas.Render.Probe: rendering %d frame(s) as %ls...", Frames, *Want);

		// Rooted for the render: the job holds the sequence by soft path, and a transient one with no
		// other reference is exactly what GC takes mid-render.
		TStrongObjectPtr<ULevelSequence> KeepAlive(Sequence);

		EnqueueRender([Sequence, KeepAlive = MoveTemp(KeepAlive), Format, Want]() mutable
		{
			TSharedPtr<FRenderTicket> Ticket = MakeShared<FRenderTicket>();
			RenderSequenceAsync(
				Sequence,
				MoveTemp(KeepAlive),
				TEXT("UnrealCanvasRenderProbe"),
				/*CameraAspect*/ 0.f,
				/*Params*/ nullptr,
				MoveTemp(Ticket),
				[Want](const FSequenceRenderOutcome& Outcome)
				{
					if (!Outcome.bSucceeded)
					{
						UE_LOGF(LogUnrealCanvasRender, Warning, "UnrealCanvas.Render.Probe: FAILED -- %ls", *Outcome.Error);
						return;
					}

					int32 TotalFiles = 0;
					for (const TPair<FString, TArray<FString>>& Branch : Outcome.FilesByBranch)
					{
						int64 FirstSize = 0;
						if (!Branch.Value.IsEmpty())
						{
							FirstSize = IFileManager::Get().FileSize(*Branch.Value[0]);
						}
						TotalFiles += Branch.Value.Num();

						// The SIZE, because a path is not a file. An encoder that opened its output and
						// wrote no frames leaves a name behind, and a report built from names alone
						// would call that a success.
						UE_LOGF(LogUnrealCanvasRender, Display,
							"UnrealCanvas.Render.Probe:   branch '%ls': %d file(s), first %ls (%lld bytes)",
							*Branch.Key, Branch.Value.Num(),
							Branch.Value.IsEmpty() ? TEXT("<none>") : *FPaths::GetCleanFilename(Branch.Value[0]),
							FirstSize);
					}

					UE_LOGF(LogUnrealCanvasRender, Display,
						"UnrealCanvas.Render.Probe: DONE %ls -- %d branch(es), %d file(s), under %ls",
						*Want, Outcome.FilesByBranch.Num(), TotalFiles, *Outcome.OutputDir);
				},
				Format);
		});
	}

	FAutoConsoleCommand RenderProbeCommand(
		TEXT("UnrealCanvas.Render.Probe"),
		TEXT("Render a throwaway sequence through MRG and report the files written. Args: [mp4|tmv|png] [frames]"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&RenderProbe));
}

#endif // !UE_BUILD_SHIPPING
