// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_CEF3 && WITH_ENGINE && PLATFORM_WINDOWS

#include "CEF/CEFWebBrowserWindowRHIHelper.h"
#include "DynamicRHI.h"
#include "HAL/PlatformProcess.h"
#include "Math/IntPoint.h"
#include "RenderingThread.h"
#include "Textures/SlateShaderResource.h"
#include "Textures/SlateUpdatableTexture.h"

namespace UE::WebBrowser::RHIHelperTest
{
	/** Accelerated paint shares textures between D3D devices, so only the D3D RHIs have it. */
	bool HasAcceleratedPaintRHI()
	{
		const ERHIInterfaceType RHIType = RHIGetInterfaceType();
		return RHIType == ERHIInterfaceType::D3D11 || RHIType == ERHIInterfaceType::D3D12;
	}

	FIntPoint GetTextureSize(FSlateUpdatableTexture* Texture)
	{
		return Texture != nullptr ? FIntPoint(Texture->GetSlateResource()->GetWidth(), Texture->GetSlateResource()->GetHeight()) : FIntPoint::ZeroValue;
	}

	/** Keeps the render thread busy for Seconds, so a texture created next is not initialized when the game thread looks at it. */
	void HoldRenderThread(float Seconds)
	{
		ENQUEUE_RENDER_COMMAND(WebBrowserRHIHelperTestHold)([Seconds](FRHICommandListImmediate&)
		{
			FPlatformProcess::Sleep(Seconds);
		});
	}
}

/**
 * A browser's first textures initialize on the render thread, and its first resize can come before they have. The
 * resize still returns a texture of the new size, as does a resize of a texture that was lost before.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWebBrowserRHIHelperResizeBeforeInitTest, "System.Engine.WebBrowser.RHIHelper.ResizeBeforeInit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FWebBrowserRHIHelperResizeBeforeInitTest::RunTest(const FString&)
{
	using namespace UE::WebBrowser::RHIHelperTest;

	if (!HasAcceleratedPaintRHI())
	{
		AddInfo(TEXT("Accelerated paint needs a D3D11 or D3D12 RHI; skipped."));
		return true;
	}
	if (!GIsThreadedRendering)
	{
		// Without a render thread, render commands run inline, so no texture is ever caught before it initializes.
		AddInfo(TEXT("Needs a render thread to hold; skipped."));
		return true;
	}

	FCEFWebBrowserWindowRHIHelper Helper;

	HoldRenderThread(0.1f);
	FSlateUpdatableTexture* Texture = Helper.CreateSlateUpdatableTexture({ 1, 1 });
	Texture = Helper.ResizeSlateUpdatableTexture(Texture, { 64, 32 });
	TestEqual(TEXT("a resize before the texture is initialized returns one of the new size"), GetTextureSize(Texture), FIntPoint(64, 32));

	Texture = Helper.ResizeSlateUpdatableTexture(Texture, { 64, 32 });
	TestEqual(TEXT("a resize to the same size keeps it"), GetTextureSize(Texture), FIntPoint(64, 32));
	Helper.ReleaseSlateUpdatableTexture(Texture);

	FSlateUpdatableTexture* Recovered = Helper.ResizeSlateUpdatableTexture(nullptr, { 16, 8 });
	TestEqual(TEXT("a resize of a lost texture makes a new one"), GetTextureSize(Recovered), FIntPoint(16, 8));
	Helper.ReleaseSlateUpdatableTexture(Recovered);

	FlushRenderingCommands();
	return true;
}

#endif
