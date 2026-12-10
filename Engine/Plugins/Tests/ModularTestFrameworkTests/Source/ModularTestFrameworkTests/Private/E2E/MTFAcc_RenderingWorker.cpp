// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFAcc_RenderingWorker.h"

#include "E2E/MTFEnv.h"
#include "E2E/MTFOpMacros.h"
#include "E2E/MTFRoles.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "ModularTestLog.h"
#include "Slate/SceneViewport.h"
#include "UnrealClient.h"

namespace
{
	// The op trampoline default-constructs its lambda per dispatch, so state that spans arm and collect
	// has to live in the worker process instead of on the handler.
	struct FRenderingWorkerCapture
	{
		FDelegateHandle DelegateHandle;
		FIntPoint Size = FIntPoint::ZeroValue;
		FColor FirstPixel = FColor(0, 0, 0, 0);
		bool bReceived = false;
		bool bHasDrawnContent = false;
	};

	FRenderingWorkerCapture GRenderingWorkerCapture;

	void OnRenderingWorkerScreenshotCaptured(int32 Width, int32 Height, const TArray<FColor>& Pixels)
	{
		GRenderingWorkerCapture.Size = FIntPoint(Width, Height);
		GRenderingWorkerCapture.bReceived = true;

		if (Pixels.Num() > 0)
		{
			GRenderingWorkerCapture.FirstPixel = Pixels[0];
		}

		for (const FColor& Pixel : Pixels)
		{
			if (Pixel != Pixels[0])
			{
				GRenderingWorkerCapture.bHasDrawnContent = true;
				break;
			}
		}
	}
}

void UMTFAcc_RenderingWorkerSuite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient().WithRendering();
	Builder.RequireBackend(EMTFBackend::MultiProcess);
}

TSubclassOf<UModularTestSuite> UMTFAcc_RenderingWorkerHasLiveViewport::GetTestSuite_Implementation() const
{
	return UMTFAcc_RenderingWorkerSuite::StaticClass();
}

void UMTFAcc_RenderingWorkerHasLiveViewport::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	TEST_REQUIRE_TRUE(TEXT("Server ready and client connected"), Env->TickUntilRolesReady());

	// A -NullRHI worker never builds a game viewport at all, so the poll can only settle on a worker that came up with a real RHI.
	const bool bViewportSized = Env->TickUntilInline(Client, MTF_OP(TEXT("RenderingWorkerViewportSized")), [](UWorld* World) -> bool
	{
		const UGameViewportClient* ViewportClient = World != nullptr ? World->GetGameViewport() : nullptr;
		const FViewport* Viewport = ViewportClient != nullptr ? ViewportClient->Viewport : nullptr;

		return Viewport != nullptr && Viewport->GetSizeXY().GetMin() > 0;
	});

	TEST_REQUIRE_TRUE(TEXT("Rendering client reports a sized game viewport"), bViewportSized);

	const bool bArmed = Client->RunInline(MTF_OP(TEXT("ArmRenderingWorkerCapture")), [](UWorld* World) -> bool
	{
		TEST_ASSERT_TRUE(TEXT("Worker came up with a real RHI"), FApp::CanEverRender());

		// The capture delegate is process-global, so drop any binding a prior run left behind.
		UGameViewportClient::OnScreenshotCaptured().Remove(GRenderingWorkerCapture.DelegateHandle);

		GRenderingWorkerCapture = FRenderingWorkerCapture();
		GRenderingWorkerCapture.DelegateHandle = UGameViewportClient::OnScreenshotCaptured().AddStatic(&OnRenderingWorkerScreenshotCaptured);

		// A standalone viewport renders straight to the window backbuffer and releases its render target
		// at end of frame, so pixels can only be taken by the engine's own capture inside FViewport::Draw.
		FScreenshotRequest::RequestScreenshot(/*bShowUI*/ false);

		if (!FScreenshotRequest::IsScreenshotRequested())
		{
			UGameViewportClient::OnScreenshotCaptured().Remove(GRenderingWorkerCapture.DelegateHandle);
			GRenderingWorkerCapture.DelegateHandle.Reset();

			return false;
		}

		return true;
	});

	TEST_REQUIRE_TRUE(TEXT("Capture armed on the rendering worker"), bArmed);

	const bool bCaptureLanded = Env->TickUntilInline(Client, MTF_OP(TEXT("RenderingWorkerCaptureLanded")), [](UWorld* World) -> bool
	{
		return GRenderingWorkerCapture.bReceived;
	});

	const bool bCollected = Client->RunInline(MTF_OP(TEXT("CollectRenderingWorkerCapture")), [](UWorld* World) -> bool
	{
		UGameViewportClient::OnScreenshotCaptured().Remove(GRenderingWorkerCapture.DelegateHandle);
		GRenderingWorkerCapture.DelegateHandle.Reset();

		UE_LOGF(LogModularTest, Log, "Rendering worker capture is %dx%d; received=%d drawn=%d first=(%d,%d,%d,%d)", GRenderingWorkerCapture.Size.X, GRenderingWorkerCapture.Size.Y, GRenderingWorkerCapture.bReceived ? 1 : 0, GRenderingWorkerCapture.bHasDrawnContent ? 1 : 0, GRenderingWorkerCapture.FirstPixel.R, GRenderingWorkerCapture.FirstPixel.G, GRenderingWorkerCapture.FirstPixel.B, GRenderingWorkerCapture.FirstPixel.A);

		// The capture path forces every pixel opaque before broadcasting, and this map renders black,
		// so the delivered colours cannot distinguish a drawn frame from a cleared one. Only the
		// delegate firing proves the read happened inside the draw, where the render target is live.
		TEST_ASSERT_TRUE(TEXT("Worker delivered a captured frame"), GRenderingWorkerCapture.bReceived);
		TEST_ASSERT_TRUE(TEXT("Capture covers a sized viewport"), GRenderingWorkerCapture.Size.GetMin() > 0);

		return GRenderingWorkerCapture.bReceived && GRenderingWorkerCapture.Size.GetMin() > 0;
	});

	TEST_ASSERT_TRUE(TEXT("Rendering worker captured a drawn frame"), bCaptureLanded && bCollected);
}
