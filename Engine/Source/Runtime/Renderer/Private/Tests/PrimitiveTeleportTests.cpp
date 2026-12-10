// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "PrimitiveSceneInfo.h"
#include "RenderGraphBuilder.h"
#include "RenderingThread.h"
#include "Rendering/MotionVectorSimulation.h"
#include "Rendering/RenderCommandPipes.h"
#include "RenderUtils.h"
#include "RHI.h"
#include "ScenePrivate.h"
#include "StaticMeshCompiler.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPrimitiveTeleportLifecycleTest,
	"System.Renderer.Velocity.PrimitiveTeleportLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FPrimitiveTeleportLifecycleTest::RunTest(const FString& Parameters)
{
	if (!GIsRHIInitialized || !GDynamicRHI || GUsingNullRHI || !FApp::CanEverRender())
	{
		AddInfo(TEXT("Skipped: primitive scene lifecycle requires rendering and a non-null RHI."));
		return true;
	}

	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Engine cube is available"), Cube))
	{
		return false;
	}
#if WITH_EDITOR
	FStaticMeshCompilingManager::Get().FinishCompilation(MakeArrayView(&Cube, 1));
#endif

	TStrongObjectPtr<UWorld> World(NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient));
	World->WorldType = EWorldType::EditorPreview;
	World->InitializeNewWorld(UWorld::InitializationValues()
		.AllowAudioPlayback(false)
		.CreatePhysicsScene(false)
		.CreateNavigation(false)
		.CreateAISystem(false)
		.ShouldSimulatePhysics(false)
		.CreateFXSystem(false)
		.SetTransactional(false));
	ON_SCOPE_EXIT
	{
		World->CleanupWorld();
		if (World->Scene)
		{
			World->Scene->Release();
			World->Scene = nullptr;
		}
		FlushRenderingCommands();
	};

	FScene* Scene = World->Scene ? World->Scene->GetRenderScene() : nullptr;
	if (Scene == nullptr)
	{
		TestNotNull(TEXT("Initialized world has a real renderer scene"), Scene);
		return false;
	}
	if (!PlatformSupportsVelocityRendering(Scene->GetShaderPlatform()))
	{
		AddInfo(TEXT("Skipped: the scene's shader platform does not support velocity rendering."));
		return true;
	}

	TStrongObjectPtr<UStaticMeshComponent> Component(NewObject<UStaticMeshComponent>(World.Get(), NAME_None, RF_Transient));
	ON_SCOPE_EXIT
	{
		Component->DestroyComponent();
		FlushRenderingCommands();
	};
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCanEverAffectNavigation(false);
	Component->bDisallowNanite = true;
	Component->SetStaticMesh(Cube);
	Component->RegisterComponentWithWorld(World.Get());
	if (!TestTrue(TEXT("Cube is registered with render state"), Component->IsRegistered() && Component->IsRenderStateCreated())
		|| !TestNotNull(TEXT("Cube has a scene proxy"), Component->GetSceneProxy()))
	{
		return false;
	}

	const FPrimitiveComponentId ComponentId = Component->GetPrimitiveSceneId();
	struct FHistorySnapshot
	{
		FMatrix Current = FMatrix::Identity;
		FMatrix Previous = FMatrix::Identity;
		bool bHasPrimitive = false;
		bool bHasPrevious = false;
	};

	// Resolve by component identity only: recreation destroys the original proxy and scene info.
	auto ProcessScene = [Scene, ComponentId]()
	{
		FHistorySnapshot Result;
		UE::RenderCommandPipe::FSyncScope SyncScope;
		ENQUEUE_RENDER_COMMAND(PrimitiveTeleportProcessScene)(
			[Scene, ComponentId, &Result](FRHICommandListImmediate& RHICmdList)
			{
				FRDGBuilder GraphBuilder(RHICmdList);
				Scene->UpdateAllPrimitiveSceneInfos(GraphBuilder, EUpdateAllPrimitiveSceneInfosAsyncOps::None);
				GraphBuilder.Execute();
				if (const FPrimitiveSceneInfo* SceneInfo = Scene->GetPrimitiveSceneInfo(ComponentId))
				{
					Result.bHasPrimitive = true;
					Result.Current = Scene->PrimitiveTransforms[SceneInfo->GetIndex()];
					Result.bHasPrevious = Scene->GetPreviousLocalToWorld(SceneInfo, Result.Previous);
				}
			});
		FlushRenderingCommands();
		return Result;
	};
	auto StartFrame = [Scene]()
	{
		ENQUEUE_RENDER_COMMAND(PrimitiveTeleportStartFrame)(
			[Scene](FRHICommandListImmediate& RHICmdList)
			{
				Scene->StartFrame();
			});
		FlushRenderingCommands();
	};
	auto TestHistory = [this](const TCHAR* What, const FHistorySnapshot& Snapshot, const FMatrix& ExpectedPrevious)
	{
		TestTrue(FString::Printf(TEXT("%s: surviving primitive"), What), Snapshot.bHasPrimitive);
		TestTrue(FString::Printf(TEXT("%s: velocity history"), What), Snapshot.bHasPrevious);
		TestTrue(FString::Printf(TEXT("%s: exact previous matrix"), What), Snapshot.Previous.Equals(ExpectedPrevious, 0.0));
	};
	auto TestTeleport = [this, &TestHistory, &Component](const TCHAR* What, const FHistorySnapshot& Snapshot)
	{
		TestHistory(What, Snapshot, Snapshot.Current);
		TestTrue(FString::Printf(TEXT("%s: final render transform"), What),
			Snapshot.Current.Equals(Component->GetRenderMatrix(), 0.0));
	};

	const FHistorySnapshot Initial = ProcessScene();
	TestHistory(TEXT("Initial registration"), Initial, Component->GetRenderMatrix());
	StartFrame();
	Component->SetWorldLocation(FVector(100.0, 0.0, 0.0));
	Component->SendRenderTransform_Concurrent();
	const FHistorySnapshot Moved = ProcessScene();
	TestHistory(TEXT("Ordinary movement"), Moved, Initial.Current);
	TestFalse(TEXT("Ordinary movement retains a nonzero delta"), Moved.Previous.Equals(Moved.Current, 0.0));
	Component->RecreateRenderState_Concurrent();
	const FHistorySnapshot Recreated = ProcessScene();
	TestHistory(TEXT("Ordinary recreation"), Recreated, Moved.Previous);
	TestTrue(TEXT("Ordinary recreation retains current matrix"), Recreated.Current.Equals(Moved.Current, 0.0));

	StartFrame();
	Component->SetWorldLocation(FVector(10000.0, 20000.0, 30000.0), false, nullptr, ETeleportType::TeleportPhysics);
	// Consume the GT teleport flag into the old proxy's command before replacing that proxy.
	// No scene processing may occur between this send and the recreate.
	Component->SendRenderTransform_Concurrent();
	Component->RecreateRenderState_Concurrent();
	const FHistorySnapshot Teleported = ProcessScene();
	TestTeleport(TEXT("Teleport command followed by recreation"), Teleported);

	StartFrame();
	Component->SetWorldLocation(FVector(10025.0, 20000.0, 30000.0));
	Component->SendRenderTransform_Concurrent();
	const FHistorySnapshot AfterTeleport = ProcessScene();
	TestHistory(TEXT("Movement after teleport"), AfterTeleport, Teleported.Current);
	TestFalse(TEXT("Teleport does not suppress subsequent movement"), AfterTeleport.Previous.Equals(AfterTeleport.Current, 0.0));

	StartFrame();
	Component->SetWorldLocation(FVector(40000.0, 50000.0, 60000.0), false, nullptr, ETeleportType::TeleportPhysics);
	Component->SendRenderTransform_Concurrent();
	Component->DestroyRenderState_Concurrent();
	const FHistorySnapshot Removed = ProcessScene();
	TestFalse(TEXT("Removed primitive is absent"), Removed.bHasPrimitive);
	TestFalse(TEXT("Absent primitive exposes no history"), Removed.bHasPrevious);
	// An update with no surviving primitive must not consume the pending RT teleport.
	Component->RecreateRenderState_Concurrent();
	TestTeleport(TEXT("Pending teleport survives an absent scene update"), ProcessScene());

	StartFrame();
	Component->DestroyRenderState_Concurrent();
	const FHistorySnapshot Absent = ProcessScene();
	TestFalse(TEXT("Render state is absent before teleport"), Absent.bHasPrimitive);
	Component->SetWorldLocation(FVector(70000.0, 80000.0, 90000.0), false, nullptr, ETeleportType::TeleportPhysics);
	Component->RecreateRenderState_Concurrent();
	TestTeleport(TEXT("Teleport while render state is absent"), ProcessScene());

	StartFrame();
	Component->SetWorldLocation(FVector(90000.0, 100000.0, 110000.0), false, nullptr, ETeleportType::TeleportPhysics);
	Component->SendRenderTransform_Concurrent();
	Component->DestroyRenderState_Concurrent();
	ProcessScene();
	for (int32 FrameIndex = 0; FrameIndex < 101; ++FrameIndex)
	{
		StartFrame();
	}
	const FTransform StalePreviousTransform(FVector(-1000.0, -2000.0, -3000.0));
	FMotionVectorSimulation::Get().SetPreviousTransform(Component.Get(), StalePreviousTransform);
	Component->RecreateRenderState_Concurrent();
	TestTeleport(TEXT("Pending teleport survives velocity-history trimming"), ProcessScene());
	FMotionVectorSimulation::Get().ClearPreviousTransform(Component.Get());

	StartFrame();
	Component->SetWorldLocation(FVector(110000.0, 120000.0, 130000.0), false, nullptr, ETeleportType::TeleportPhysics);
	Component->SendRenderTransform_Concurrent();
	// Reset is queued after teleport recording but before the scene applies its transform.
	Component->ResetSceneVelocity();
	TestTeleport(TEXT("Velocity reset preserves pending teleport without recreation"), ProcessScene());
	return true;
}

#endif
