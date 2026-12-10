// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Algo/Count.h"
#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Math/Color.h"
#include "MediaDelegates.h"
#include "MediaTexture.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreMiscDefines.h"
#include "Misc/MediaTextureResource.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MediaTextureResourceReleaseTest
{
	/**
	 * Records every texture reported through OnMediaTextureResourceReleased_RenderThread while
	 * in scope. Subscribes and unsubscribes on the render thread so the delegate is never
	 * modified while a render-thread broadcast is in progress.
	 */
	class FReleaseRecorder
	{
	public:
		UE_NONCOPYABLE(FReleaseRecorder);

		FReleaseRecorder()
		{
			ENQUEUE_RENDER_COMMAND(MediaTextureResourceReleaseTest_Subscribe)(
				[this](FRHICommandListImmediate&)
				{
					Handle = FMediaDelegates::OnMediaTextureResourceReleased_RenderThread.AddLambda(
						[this](FRHITexture* Texture)
						{
							Released.Add(Texture);
						});
				});
			FlushRenderingCommands();
		}

		~FReleaseRecorder()
		{
			ENQUEUE_RENDER_COMMAND(MediaTextureResourceReleaseTest_Unsubscribe)(
				[this](FRHICommandListImmediate&)
				{
					FMediaDelegates::OnMediaTextureResourceReleased_RenderThread.Remove(Handle);
				});
			FlushRenderingCommands();
		}

		/** Number of notifications for Texture. The delegate is process-wide, so other media textures may report too. */
		int32 CountFor(const FRHITexture* Texture) const
		{
			return Algo::Count(Released, Texture);
		}

		/** Written on the render thread; only read on the game thread after FlushRenderingCommands. */
		TArray<FRHITexture*> Released;

	private:
		FDelegateHandle Handle;
	};

	/** Creates a media texture whose resource has been initialized, i.e. cleared into its first intermediate target. */
	static TStrongObjectPtr<UMediaTexture> MakeInitializedMediaTexture()
	{
		TStrongObjectPtr<UMediaTexture> Texture(NewObject<UMediaTexture>());
		Texture->UpdateResource();
		FlushRenderingCommands();
		return Texture;
	}
}

/**
 * A mid-session replacement of the intermediate target must notify subscribers for the
 * outgoing target. Without it, per-texture GPU state keyed on that target (TMV sparse-output
 * tile mappings) is never released and keeps its memory for the rest of the session.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaTextureResourceReleaseOnReplaceTest,
	"System.Media.Assets.TextureResource.ReleaseNotifiedWhenTargetReplaced",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FMediaTextureResourceReleaseOnReplaceTest::RunTest(const FString&)
{
	using namespace MediaTextureResourceReleaseTest;

	TStrongObjectPtr<UMediaTexture> Texture = MakeInitializedMediaTexture();
	FMediaTextureResource* Resource = static_cast<FMediaTextureResource*>(Texture->GetResource());
	if (!TestNotNull(TEXT("media texture resource"), Resource))
	{
		return false;
	}

	FReleaseRecorder Recorder;
	FRHITexture* InitialTarget = nullptr;
	FRHITexture* ReplacementTarget = nullptr;

	ENQUEUE_RENDER_COMMAND(MediaTextureResourceReleaseTest_ReplaceTarget)(
		[Resource, &InitialTarget, &ReplacementTarget](FRHICommandListImmediate&)
		{
			InitialTarget = Resource->GetRenderTargetTexture();

			FMediaTextureResource::FRenderParams Params;
			Params.CanClear = true;
			Params.ClearColor = FLinearColor(0.25f, 0.5f, 0.75f, 1.0f);
			Params.Rate = 0.0f;
			Resource->Render(Params);

			ReplacementTarget = Resource->GetRenderTargetTexture();
		});
	FlushRenderingCommands();

	if (!TestNotNull(TEXT("initial target"), InitialTarget)
		|| !TestTrue(TEXT("clearing replaced the target"), ReplacementTarget != nullptr && ReplacementTarget != InitialTarget))
	{
		return false;
	}

	TestEqual(TEXT("release notifications for the replaced target"), Recorder.CountFor(InitialTarget), 1);
	TestEqual(TEXT("release notifications for the live target"), Recorder.CountFor(ReplacementTarget), 0);

	return true;
}

/** Releasing the resource notifies subscribers for its intermediate target. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaTextureResourceReleaseOnReleaseRHITest,
	"System.Media.Assets.TextureResource.ReleaseNotifiedOnReleaseRHI",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FMediaTextureResourceReleaseOnReleaseRHITest::RunTest(const FString&)
{
	using namespace MediaTextureResourceReleaseTest;

	TStrongObjectPtr<UMediaTexture> Texture = MakeInitializedMediaTexture();
	FMediaTextureResource* Resource = static_cast<FMediaTextureResource*>(Texture->GetResource());
	if (!TestNotNull(TEXT("media texture resource"), Resource))
	{
		return false;
	}

	FRHITexture* CurrentTarget = nullptr;
	ENQUEUE_RENDER_COMMAND(MediaTextureResourceReleaseTest_GetTarget)(
		[Resource, &CurrentTarget](FRHICommandListImmediate&)
		{
			CurrentTarget = Resource->GetRenderTargetTexture();
		});
	FlushRenderingCommands();

	if (!TestNotNull(TEXT("current target"), CurrentTarget))
	{
		return false;
	}

	FReleaseRecorder Recorder;
	Texture->ReleaseResource();
	FlushRenderingCommands();

	TestEqual(TEXT("release notifications for the current target"), Recorder.CountFor(CurrentTarget), 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
