// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PrimitiveToolset.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/AutomationTest.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FPrimitiveToolsetSpec, "AIAssistant.Toolsets.EditorToolset.PrimitiveToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	TArray<TStrongObjectPtr<AActor>> SpawnedActors;

	// Spawns a plain actor with a real, registered root SceneComponent (mirroring what the
	// editor's "place actor" flow gives an empty actor), tracked for destruction in AfterEach.
	AActor* SpawnTestActor()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			return nullptr;
		}
		AActor* Actor = World->SpawnActor<AActor>();
		if (!Actor)
		{
			return nullptr;
		}
		USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		SpawnedActors.Add(TStrongObjectPtr<AActor>(Actor));
		return Actor;
	}

	// Asserts the component's relative translation/rotation/scale and world-space bounding
	// extent all match expectations, within tolerance.
	void CheckTransformAndBounds(
		FAutomationTestBase& Test, UStaticMeshComponent* Component,
		const FVector& ExpectedTranslation, const FRotator& ExpectedRotation,
		const FVector& ExpectedScale, const FVector& ExpectedExtent,
		double Delta = 0.01, double BoundsDelta = 1.0)
	{
		const FTransform RelativeTransform = Component->GetRelativeTransform();
		const FVector Translation = RelativeTransform.GetTranslation();
		const FRotator Rotation = Component->GetRelativeRotation();
		const FVector Scale = RelativeTransform.GetScale3D();
		FVector Origin, Extent;
		float SphereRadius;
		UKismetSystemLibrary::GetComponentBounds(Component, Origin, Extent, SphereRadius);

		Test.TestEqual(TEXT("Translation.X"), Translation.X, ExpectedTranslation.X, Delta);
		Test.TestEqual(TEXT("Translation.Y"), Translation.Y, ExpectedTranslation.Y, Delta);
		Test.TestEqual(TEXT("Translation.Z"), Translation.Z, ExpectedTranslation.Z, Delta);
		Test.TestEqual(TEXT("Rotation.Roll"), Rotation.Roll, ExpectedRotation.Roll, Delta);
		Test.TestEqual(TEXT("Rotation.Pitch"), Rotation.Pitch, ExpectedRotation.Pitch, Delta);
		Test.TestEqual(TEXT("Rotation.Yaw"), Rotation.Yaw, ExpectedRotation.Yaw, Delta);
		Test.TestEqual(TEXT("Scale.X"), Scale.X, ExpectedScale.X, Delta);
		Test.TestEqual(TEXT("Scale.Y"), Scale.Y, ExpectedScale.Y, Delta);
		Test.TestEqual(TEXT("Scale.Z"), Scale.Z, ExpectedScale.Z, Delta);
		Test.TestEqual(TEXT("Extent.X"), Extent.X, ExpectedExtent.X, BoundsDelta);
		Test.TestEqual(TEXT("Extent.Y"), Extent.Y, ExpectedExtent.Y, BoundsDelta);
		Test.TestEqual(TEXT("Extent.Z"), Extent.Z, ExpectedExtent.Z, BoundsDelta);
	}

END_DEFINE_SPEC(FPrimitiveToolsetSpec)

void FPrimitiveToolsetSpec::Define()
{
	AfterEach([this]()
	{
		for (const TStrongObjectPtr<AActor>& Actor : SpawnedActors)
		{
			if (Actor.IsValid())
			{
				Actor->Destroy();
			}
		}
		SpawnedActors.Reset();
	});

	Describe(TEXT("AddCube"), [this]()
	{
		It(TEXT("adds a cube with the correct name, type, transform, and bounds"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FTransform LocalTransform(FRotator::ZeroRotator, FVector(10, 20, 30), FVector(1, 1, 1));
			UStaticMeshComponent* Component = UPrimitiveToolset::AddCube(
				Actor, TEXT("TestCube"), FVector(200, 300, 400), LocalTransform);
			if (!TestNotNull(TEXT("Component added"), Component))
			{
				return;
			}
			TestEqual(TEXT("Name matches"), Component->GetName(), FString(TEXT("TestCube")));
			TArray<UStaticMeshComponent*> Components;
			Actor->GetComponents(Components);
			TestTrue(TEXT("Component is on the actor"), Components.Contains(Component));
			// (200/100)*1, (300/100)*1, (400/100)*1
			CheckTransformAndBounds(
				*this, Component, FVector(10, 20, 30), FRotator::ZeroRotator,
				FVector(2, 3, 4), FVector(100, 150, 200));
		});

		It(TEXT("raises on a non-positive dimension component"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FVector InvalidDimensions[] = {
				FVector(-1, 100, 100), FVector(100, -1, 100), FVector(100, 100, -1),
				FVector(0, 100, 100), FVector(100, 0, 100), FVector(100, 100, 0),
			};
			for (const FVector& Dims : InvalidDimensions)
			{
				const FString Error = CaptureError([&]()
				{
					UPrimitiveToolset::AddCube(Actor, TEXT("Cube"), Dims, TOptional<FTransform>());
				});
				TestFalse(FString::Printf(TEXT("Raises for dimensions %s"), *Dims.ToString()), Error.IsEmpty());
			}
		});

		It(TEXT("raises when the local transform's scale has a non-positive component"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FVector InvalidScales[] = {
				FVector(-1, 1, 1), FVector(1, -1, 1), FVector(1, 1, -1),
				FVector(0, 1, 1), FVector(1, 0, 1), FVector(1, 1, 0),
			};
			for (const FVector& Scale : InvalidScales)
			{
				const FTransform LocalTransform(FRotator::ZeroRotator, FVector::ZeroVector, Scale);
				const FString Error = CaptureError([&]()
				{
					UPrimitiveToolset::AddCube(Actor, TEXT("Cube"), TOptional<FVector>(), LocalTransform);
				});
				TestFalse(FString::Printf(TEXT("Raises for scale %s"), *Scale.ToString()), Error.IsEmpty());
			}
		});
	});

	Describe(TEXT("AddSphere"), [this]()
	{
		It(TEXT("adds a sphere with the correct name, type, transform, and bounds"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FTransform LocalTransform(FRotator::ZeroRotator, FVector(10, 20, 30), FVector(3, 3, 3));
			UStaticMeshComponent* Component = UPrimitiveToolset::AddSphere(
				Actor, TEXT("TestSphere"), 100.f, LocalTransform);
			if (!TestNotNull(TEXT("Component added"), Component))
			{
				return;
			}
			TestEqual(TEXT("Name matches"), Component->GetName(), FString(TEXT("TestSphere")));
			// (100/50) * 3
			CheckTransformAndBounds(
				*this, Component, FVector(10, 20, 30), FRotator::ZeroRotator,
				FVector(6, 6, 6), FVector(300, 300, 300));
		});

		It(TEXT("raises on a non-positive radius"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			for (float Radius : {0.f, -1.f})
			{
				const FString Error = CaptureError([&]()
				{
					UPrimitiveToolset::AddSphere(Actor, TEXT("Sphere"), Radius, TOptional<FTransform>());
				});
				TestFalse(FString::Printf(TEXT("Raises for radius %f"), Radius), Error.IsEmpty());
			}
		});
	});

	Describe(TEXT("AddCylinder"), [this]()
	{
		It(TEXT("adds a cylinder with the correct name, type, transform, and bounds"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FTransform LocalTransform(FRotator::ZeroRotator, FVector(10, 20, 30), FVector(2, 2, 2));
			UStaticMeshComponent* Component = UPrimitiveToolset::AddCylinder(
				Actor, TEXT("TestCylinder"), 25.f, 200.f, LocalTransform);
			if (!TestNotNull(TEXT("Component added"), Component))
			{
				return;
			}
			TestEqual(TEXT("Name matches"), Component->GetName(), FString(TEXT("TestCylinder")));
			// (25/50)*2, (25/50)*2, (200/100)*2
			CheckTransformAndBounds(
				*this, Component, FVector(10, 20, 30), FRotator::ZeroRotator,
				FVector(1, 1, 4), FVector(50, 50, 200));
		});

		It(TEXT("raises on a non-positive radius or height"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			auto CheckRaises = [&](TOptional<float> Radius, TOptional<float> Height, const TCHAR* Label)
			{
				const FString Error = CaptureError([&]()
				{
					UPrimitiveToolset::AddCylinder(Actor, TEXT("Cylinder"), Radius, Height, TOptional<FTransform>());
				});
				TestFalse(FString::Printf(TEXT("Raises for %s"), Label), Error.IsEmpty());
			};
			CheckRaises(0.f, TOptional<float>(), TEXT("radius=0"));
			CheckRaises(-1.f, TOptional<float>(), TEXT("radius=-1"));
			CheckRaises(TOptional<float>(), 0.f, TEXT("height=0"));
			CheckRaises(TOptional<float>(), -1.f, TEXT("height=-1"));
		});
	});

	Describe(TEXT("AddCone"), [this]()
	{
		It(TEXT("adds a cone with the correct name, type, transform, and bounds"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FTransform LocalTransform(FRotator::ZeroRotator, FVector(10, 20, 30), FVector(1, 2, 1));
			UStaticMeshComponent* Component = UPrimitiveToolset::AddCone(
				Actor, TEXT("TestCone"), 100.f, 50.f, LocalTransform);
			if (!TestNotNull(TEXT("Component added"), Component))
			{
				return;
			}
			TestEqual(TEXT("Name matches"), Component->GetName(), FString(TEXT("TestCone")));
			// (100/50)*1, (100/50)*2, (50/100)*1
			CheckTransformAndBounds(
				*this, Component, FVector(10, 20, 30), FRotator::ZeroRotator,
				FVector(2, 4, 0.5), FVector(100, 200, 25));
		});

		It(TEXT("raises on a non-positive radius or height"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			auto CheckRaises = [&](TOptional<float> Radius, TOptional<float> Height, const TCHAR* Label)
			{
				const FString Error = CaptureError([&]()
				{
					UPrimitiveToolset::AddCone(Actor, TEXT("Cone"), Radius, Height, TOptional<FTransform>());
				});
				TestFalse(FString::Printf(TEXT("Raises for %s"), Label), Error.IsEmpty());
			};
			CheckRaises(0.f, TOptional<float>(), TEXT("radius=0"));
			CheckRaises(-1.f, TOptional<float>(), TEXT("radius=-1"));
			CheckRaises(TOptional<float>(), 0.f, TEXT("height=0"));
			CheckRaises(TOptional<float>(), -1.f, TEXT("height=-1"));
		});
	});

	Describe(TEXT("Rotation"), [this]()
	{
		It(TEXT("preserves the local transform's rotation for every primitive type"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			const FRotator Rotation(15, 30, 45);
			const FTransform LocalTransform(Rotation, FVector::ZeroVector, FVector(1, 1, 1));

			UStaticMeshComponent* Cube = UPrimitiveToolset::AddCube(
				Actor, TEXT("Cube"), TOptional<FVector>(), LocalTransform);
			UStaticMeshComponent* Sphere = UPrimitiveToolset::AddSphere(
				Actor, TEXT("Sphere"), TOptional<float>(), LocalTransform);
			UStaticMeshComponent* Cylinder = UPrimitiveToolset::AddCylinder(
				Actor, TEXT("Cylinder"), TOptional<float>(), TOptional<float>(), LocalTransform);
			UStaticMeshComponent* Cone = UPrimitiveToolset::AddCone(
				Actor, TEXT("Cone"), TOptional<float>(), TOptional<float>(), LocalTransform);

			const TPair<UStaticMeshComponent*, const TCHAR*> Cases[] = {
				{Cube, TEXT("Cube")}, {Sphere, TEXT("Sphere")}, {Cylinder, TEXT("Cylinder")}, {Cone, TEXT("Cone")},
			};
			for (const auto& Case : Cases)
			{
				if (!TestNotNull(Case.Value, Case.Key))
				{
					continue;
				}
				const FRotator ActualRotation = Case.Key->GetRelativeRotation();
				TestEqual(FString::Printf(TEXT("%s roll"), Case.Value), ActualRotation.Roll, Rotation.Roll, 0.01);
				TestEqual(FString::Printf(TEXT("%s pitch"), Case.Value), ActualRotation.Pitch, Rotation.Pitch, 0.01);
				TestEqual(FString::Printf(TEXT("%s yaw"), Case.Value), ActualRotation.Yaw, Rotation.Yaw, 0.01);
			}
		});
	});

	Describe(TEXT("Multiple primitives"), [this]()
	{
		It(TEXT("adds all four primitive types to a single actor"), [this]()
		{
			AActor* Actor = SpawnTestActor();
			if (!TestNotNull(TEXT("Actor spawned"), Actor))
			{
				return;
			}
			UStaticMeshComponent* Cube = UPrimitiveToolset::AddCube(
				Actor, TEXT("Cube"), TOptional<FVector>(), TOptional<FTransform>());
			UStaticMeshComponent* Sphere = UPrimitiveToolset::AddSphere(
				Actor, TEXT("Sphere"), TOptional<float>(), TOptional<FTransform>());
			UStaticMeshComponent* Cylinder = UPrimitiveToolset::AddCylinder(
				Actor, TEXT("Cylinder"), TOptional<float>(), TOptional<float>(), TOptional<FTransform>());
			UStaticMeshComponent* Cone = UPrimitiveToolset::AddCone(
				Actor, TEXT("Cone"), TOptional<float>(), TOptional<float>(), TOptional<FTransform>());

			TArray<UStaticMeshComponent*> Components;
			Actor->GetComponents(Components);
			TestTrue(TEXT("Cube is on the actor"), Components.Contains(Cube));
			TestTrue(TEXT("Sphere is on the actor"), Components.Contains(Sphere));
			TestTrue(TEXT("Cylinder is on the actor"), Components.Contains(Cylinder));
			TestTrue(TEXT("Cone is on the actor"), Components.Contains(Cone));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
