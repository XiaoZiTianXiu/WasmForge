// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for silent T-pose triage on the UAFComponent. Content independent.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFCoverageCommon.h"

#include "CQTest.h"
#include "UAFPoseSearchTestTypes.h"

#include "Components/SceneComponent.h"
#include "Engine/EngineTypes.h"

namespace UE::UAF::Coverage::OutputTriage
{
	using namespace UE::UAF::Coverage::PoseSearchHarness;

	// Starts a UAFComponent on an actor; InConfigure runs on the component before it registers
	static UUAFComponent* StartComponent(FActorTestSpawner& InSpawner, UUAFSystem* InSystem, bool bInWithMesh, TFunctionRef<void(UUAFComponent&)> InConfigure)
	{
		AActor& Actor = InSpawner.SpawnActor<AActor>();
		if (bInWithMesh)
		{
			USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(&Actor, TEXT("CovMesh"));
			Mesh->SetSkeletalMeshAsset(LoadCubeMesh());
			Mesh->bEnableAnimation = false;
			Actor.SetRootComponent(Mesh);
			Actor.AddInstanceComponent(Mesh);
			Mesh->RegisterComponent();
		}
		else
		{
			USceneComponent* Root = NewObject<USceneComponent>(&Actor, TEXT("CovRoot"));
			Actor.SetRootComponent(Root);
			Actor.AddInstanceComponent(Root);
			Root->RegisterComponent();
		}

		UUAFComponent* Component = NewObject<UUAFComponent>(&Actor, TEXT("CovUAF"));
		Component->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_System>(InSystem));
		InConfigure(*Component);
		Actor.AddInstanceComponent(Component);
		Component->RegisterComponent();
		return Component;
	}

	static UUAFSystem* MakeEmptySystem()
	{
		UUAFSystem* System = Cast<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
		if (System)
		{
			UUAFRigVMAssetLibrary::RecompileVM(System);
		}
		return System;
	}
}

TEST_CLASS(FUAFOutputTriageTests, "Animation.UAF.Coverage.OutputTriage")
{
	AFTER_EACH()
	{
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}

	// CovID: G3-224 - Silent T-pose triage: misconfigured output must leave a log entry
	TEST_METHOD(MisconfiguredOutputComponent_LeavesALogEntry)
	{
		using namespace UE::UAF::Coverage::OutputTriage;

		UUAFSystem* System = MakeEmptySystem();
		ASSERT_THAT(IsNotNull(System));

		// No skeletal mesh at all: the component warns that it has nothing to output to
		{
			FActorTestSpawner Spawner;
			TestRunner->AddExpectedMessagePlain(TEXT("Could not find a valid mesh component to use for system output"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
			FLogCapture Capture(TEXT("LogAnimation"), ELogVerbosity::VeryVerbose);
			UUAFComponent* Component = StartComponent(Spawner, System, /*bInWithMesh=*/false, [](UUAFComponent&) {});
			ASSERT_THAT(IsNotNull(Component));
			++GFrameCounter;
			Spawner.GetWorld().Tick(LEVELTICK_All, UE::UAF::Coverage::DefaultTickDelta);
			ASSERT_THAT(IsTrue(Capture.CountContaining(TEXT("Could not find a valid mesh component to use for system output")) > 0));
		}

		// Output Component names a component the actor does not have: output silently falls back to the first mesh
		{
			FActorTestSpawner Spawner;
			FLogCapture Capture(TEXT("LogAnimation"), ELogVerbosity::Warning);
			UUAFComponent* Component = StartComponent(Spawner, System, /*bInWithMesh=*/true, [](UUAFComponent& InComponent)
			{
				const FStructProperty* OutputProperty = CastField<FStructProperty>(UUAFComponent::StaticClass()->FindPropertyByName(TEXT("OutputComponent")));
				if (OutputProperty)
				{
					FComponentReference* Reference = OutputProperty->ContainerPtrToValuePtr<FComponentReference>(&InComponent);
					Reference->ComponentProperty = TEXT("NoSuchMeshComponent");
				}
			});
			ASSERT_THAT(IsNotNull(Component));
			ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));
			++GFrameCounter;
			Spawner.GetWorld().Tick(LEVELTICK_All, UE::UAF::Coverage::DefaultTickDelta);

#if UAF_COVERAGE_KNOWN_BUGS
			// KNOWN BUG (docs DOC-013/DOC-346: "currently none"): a misconfigured Output Component is silently replaced by
			// the actor's first SkeletalMeshComponent. UUAFComponent::DetermineSkeletalMeshComponent (AnimNextComponent.cpp:1178)
			// falls back to FindComponentByClass without logging, so a mesh other than the intended one is driven and the
			// intended mesh T-poses with nothing in the log. Repro: this block with UAF_COVERAGE_KNOWN_BUGS=1.
			ASSERT_THAT(IsTrue(Capture.CountContaining(TEXT("NoSuchMeshComponent")) > 0));
#endif
		}
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
