// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"
#include "MediaTexture.h"
#include "MediaTextureTracker.h"
#include "Misc/AutomationTest.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "Shared/MediaSourceRenderer.h"
#include "StreamMediaSource.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MediaSourceRendererReleaseTest
{
	struct FFixture
	{
		TStrongObjectPtr<UStreamMediaSource> Source;
		TStrongObjectPtr<UMediaSourceRenderer> Renderer;
		TStrongObjectPtr<UMediaTexture> Texture;
	};

	/**
	 * Opens a renderer on a source that never delivers a frame, so the test decides when the
	 * capture happens. The address is RFC 5737 TEST-NET-1, guaranteed unroutable.
	 *
	 * @return false if no media player factory accepted the URL, in which case Open() already
	 *         closed the renderer and there is nothing to capture.
	 */
	static bool Open(FFixture& OutFixture)
	{
		OutFixture.Source.Reset(NewObject<UStreamMediaSource>(GetTransientPackage()));
		OutFixture.Source->StreamUrl = TEXT("http://192.0.2.1/none.mp4");
		OutFixture.Renderer.Reset(NewObject<UMediaSourceRenderer>(GetTransientPackage()));
		OutFixture.Texture.Reset(OutFixture.Renderer->Open(OutFixture.Source.Get()));

		// Open() registers the texture with the tracker and unregisters it again in Close().
		return OutFixture.Texture.IsValid() && (FMediaTextureTracker::Get().GetObjects(OutFixture.Texture.Get()) != nullptr);
	}

	/** Runs the capture branch of the next Tick(): the renderer treats a non-zero aspect ratio as a rendered frame. */
	static void SimulateFrameReady(UMediaTexture& Texture)
	{
		Texture.CurrentAspectRatio = 1.0f;
	}

	/** Lets the render thread and the GPU finish everything queued so far. */
	static void DrainGPU()
	{
		ENQUEUE_RENDER_COMMAND(MediaSourceRendererReleaseTest_DrainGPU)(
			[](FRHICommandListImmediate& RHICmdList)
			{
				RHICmdList.SubmitAndBlockUntilGPUIdle();
			});
		FlushRenderingCommands();
	}

	/**
	 * Ticks the renderer, draining the GPU before each tick, until the media texture's resource
	 * is released or the attempts run out. Some RHIs report a fence as signalled only once
	 * later work has been submitted, hence more than one attempt.
	 */
	static bool TickUntilReleased(UMediaSourceRenderer& Renderer, const UMediaTexture& Texture)
	{
		constexpr int32 MaxAttempts = 100;
		for (int32 Attempt = 0; (Attempt < MaxAttempts) && (Texture.GetResource() != nullptr); ++Attempt)
		{
			DrainGPU();
			Renderer.Tick(0.0f);
		}
		return Texture.GetResource() == nullptr;
	}
}

/**
 * The thumbnail copy is only recorded when the capture tick returns, so the media texture's
 * resource it reads must survive that tick and be released once the GPU has finished the copy.
 * Releasing it on the capture tick lets its samples and output go while the copy may still read
 * them.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaSourceRendererReleaseAfterCopyTest,
	"System.Plugins.MediaPlayerEditor.MediaSourceRenderer.ReleasesResourceAfterThumbnailCopy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FMediaSourceRendererReleaseAfterCopyTest::RunTest(const FString&)
{
	using namespace MediaSourceRendererReleaseTest;

	FFixture Fixture;
	if (!Open(Fixture))
	{
		AddWarning(TEXT("No media player factory accepted the test URL, so no capture ran. This run proves nothing."));
		return true;
	}

	SimulateFrameReady(*Fixture.Texture);
	Fixture.Renderer->Tick(0.0f);

	if (!TestNotNull(TEXT("thumbnail handed to the source by the capture tick"), Fixture.Source->GetThumbnail()))
	{
		return false;
	}
	TestNotNull(TEXT("media texture resource kept through the capture tick"), Fixture.Texture->GetResource());
	TestTrue(TEXT("media texture resource released once the GPU finished the copy"),
		TickUntilReleased(*Fixture.Renderer, *Fixture.Texture));

	return true;
}

/**
 * Regenerating a thumbnail before the previous copy has finished recreates the resource right
 * away. The pending release belongs to the old resource and must not take the new one with it.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaSourceRendererReopenBeforeCopyTest,
	"System.Plugins.MediaPlayerEditor.MediaSourceRenderer.ReopenBeforeCopyCompletesKeepsNewResource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FMediaSourceRendererReopenBeforeCopyTest::RunTest(const FString&)
{
	using namespace MediaSourceRendererReleaseTest;

	FFixture Fixture;
	if (!Open(Fixture))
	{
		AddWarning(TEXT("No media player factory accepted the test URL, so no capture ran. This run proves nothing."));
		return true;
	}

	SimulateFrameReady(*Fixture.Texture);
	Fixture.Renderer->Tick(0.0f);

	UMediaTexture* ReopenedTexture = Fixture.Renderer->Open(Fixture.Source.Get());
	if (!TestEqual(TEXT("reopen reuses the media texture"), ReopenedTexture, Fixture.Texture.Get())
		|| !TestNotNull(TEXT("media texture resource recreated by the reopen"), Fixture.Texture->GetResource()))
	{
		return false;
	}

	// Well past the point where the first copy's fence has signalled.
	for (int32 Tick = 0; Tick < 3; ++Tick)
	{
		DrainGPU();
		Fixture.Renderer->Tick(0.0f);
	}

	TestNotNull(TEXT("recreated media texture resource kept after the first copy completed"), Fixture.Texture->GetResource());

	// The capture's Close() also unregisters from the texture tracker, which later tests count.
	SimulateFrameReady(*Fixture.Texture);
	Fixture.Renderer->Tick(0.0f);
	TestTrue(TEXT("recreated media texture resource released once its own copy finished"),
		TickUntilReleased(*Fixture.Renderer, *Fixture.Texture));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
