// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "RenderingThread.h"
#include "RHI.h"
#include "ScenePrivate.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBoneTeleportLifecycleTest,
	"System.Renderer.Velocity.BoneTeleportLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FBoneTeleportLifecycleTest::RunTest(const FString& Parameters)
{
	if (!GIsRHIInitialized || !GDynamicRHI || GUsingNullRHI || !FApp::CanEverRender())
	{
		AddInfo(TEXT("Skipped: skinned mesh lifecycle requires rendering and a non-null RHI."));
		return true;
	}

	USkeletalMesh* SkeletalMesh = LoadObject<USkeletalMesh>(
		nullptr, TEXT("/Engine/EditorMeshes/SkeletalMesh/DefaultSkeletalMesh.DefaultSkeletalMesh"));
	if (!TestNotNull(TEXT("Default skeletal mesh is available"), SkeletalMesh))
	{
		return false;
	}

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

	auto MakeComponent = [&]()
	{
		TStrongObjectPtr<USkeletalMeshComponent> Component(
			NewObject<USkeletalMeshComponent>(World.Get(), NAME_None, RF_Transient));
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCanEverAffectNavigation(false);
		Component->SetSkinnedAssetAndUpdate(SkeletalMesh);
		Component->RegisterComponentWithWorld(World.Get());
		return Component;
	};

	TStrongObjectPtr<USkeletalMeshComponent> VisibleComponent = MakeComponent();
	ON_SCOPE_EXIT
	{
		VisibleComponent->DestroyComponent();
		FlushRenderingCommands();
	};
	if (!TestTrue(TEXT("Visible skeletal mesh has a render object"),
		VisibleComponent->IsRenderStateCreated() && VisibleComponent->GetMeshObject() != nullptr))
	{
		return false;
	}

	// Establish an ordinary one-revision update. Recreating the render state must preserve it,
	// rather than turning the recreate itself into a velocity clear.
	VisibleComponent->ForceMotionVector();
	const uint32 BeforeRecreate = VisibleComponent->GetBoneTransformRevisionNumber();
	const uint32 BeforeRecreatePrevious = VisibleComponent->GetPreviousBoneTransformRevisionNumber();
	TestEqual(TEXT("Ordinary update has revision delta one"), BeforeRecreate - BeforeRecreatePrevious, 1u);
	VisibleComponent->RecreateRenderState_Concurrent();
	TestEqual(TEXT("Ordinary recreate preserves the current revision"),
		VisibleComponent->GetBoneTransformRevisionNumber(), BeforeRecreate);
	TestEqual(TEXT("Ordinary recreate does not clear bone velocity"),
		VisibleComponent->GetBoneTransformRevisionNumber() - VisibleComponent->GetPreviousBoneTransformRevisionNumber(), 1u);

	VisibleComponent->SetWorldLocation(FVector(1000.0, 2000.0, 3000.0), false, nullptr, ETeleportType::TeleportPhysics);
	TestEqual(TEXT("Visible component teleport clears bone velocity with revision delta two"),
		VisibleComponent->GetBoneTransformRevisionNumber() - VisibleComponent->GetPreviousBoneTransformRevisionNumber(), 2u);

	TStrongObjectPtr<USkeletalMeshComponent> DirtyComponent = MakeComponent();
	ON_SCOPE_EXIT
	{
		DirtyComponent->DestroyComponent();
		FlushRenderingCommands();
	};
	DirtyComponent->ForceMotionVector();
	TestEqual(TEXT("Dirty-recreation case starts with ordinary bone velocity"),
		DirtyComponent->GetBoneTransformRevisionNumber() - DirtyComponent->GetPreviousBoneTransformRevisionNumber(), 1u);

	// A visibility change queues recreation before Mass applies its deferred teleport. The old
	// mesh object must not consume the reset that belongs to the replacement render state.
	DirtyComponent->SetVisibility(false);
	DirtyComponent->SetVisibility(true);
	TestTrue(TEXT("Visibility transition queued render-state recreation"), DirtyComponent->IsRenderStateDirty());
	const uint32 BeforeDirtyTeleport = DirtyComponent->GetBoneTransformRevisionNumber();
	DirtyComponent->SetWorldLocation(FVector(2000.0, 3000.0, 4000.0), false, nullptr, ETeleportType::TeleportPhysics);
	TestEqual(TEXT("Pending render-state recreation does not consume teleport on the old mesh object"),
		DirtyComponent->GetBoneTransformRevisionNumber(), BeforeDirtyTeleport);
	DirtyComponent->RecreateRenderState_Concurrent();
	TestEqual(TEXT("Replacement render state advances beyond the ordinary revision"),
		DirtyComponent->GetBoneTransformRevisionNumber(), BeforeDirtyTeleport + 1u);
	TestEqual(TEXT("Replacement render state consumes the pending teleport"),
		DirtyComponent->GetBoneTransformRevisionNumber() - DirtyComponent->GetPreviousBoneTransformRevisionNumber(), 2u);

	TStrongObjectPtr<USkeletalMeshComponent> PendingComponent = MakeComponent();
	ON_SCOPE_EXIT
	{
		PendingComponent->DestroyComponent();
		FlushRenderingCommands();
	};
	if (!TestNotNull(TEXT("Pending-test skeletal mesh has a render object"), PendingComponent->GetMeshObject()))
	{
		return false;
	}

	PendingComponent->ForceMotionVector();
	PendingComponent->SetSkinnedAssetAndUpdate(nullptr);
	TestNull(TEXT("Removing the asset removes the mesh object"), PendingComponent->GetMeshObject());
	const uint32 BeforeAbsentTeleport = PendingComponent->GetBoneTransformRevisionNumber();
	PendingComponent->SetWorldLocation(FVector(4000.0, 5000.0, 6000.0), false, nullptr, ETeleportType::TeleportPhysics);
	TestEqual(TEXT("Teleport remains pending while the render state is absent"),
		PendingComponent->GetBoneTransformRevisionNumber(), BeforeAbsentTeleport);

	PendingComponent->SetSkinnedAssetAndUpdate(SkeletalMesh);
	TestNotNull(TEXT("Valid mesh object returns after restoring the asset"), PendingComponent->GetMeshObject());
	TestEqual(TEXT("Returned mesh object consumes pending teleport with revision delta two"),
		PendingComponent->GetBoneTransformRevisionNumber() - PendingComponent->GetPreviousBoneTransformRevisionNumber(), 2u);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
