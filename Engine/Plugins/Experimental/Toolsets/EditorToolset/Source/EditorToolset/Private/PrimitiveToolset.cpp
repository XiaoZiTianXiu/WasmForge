// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PrimitiveToolset.h"

#include "Components/StaticMeshComponent.h"
#include "EditorToolsetHelpers.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Kismet/KismetSystemLibrary.h"

namespace
{
	constexpr const TCHAR* CubeAssetPath = TEXT("/Engine/BasicShapes/Cube");
	constexpr const TCHAR* SphereAssetPath = TEXT("/Engine/BasicShapes/Sphere");
	constexpr const TCHAR* CylinderAssetPath = TEXT("/Engine/BasicShapes/Cylinder");
	constexpr const TCHAR* ConeAssetPath = TEXT("/Engine/BasicShapes/Cone");
}

UStaticMeshComponent* UPrimitiveToolset::AddCube(
	AActor* Actor, const FString& Name, TOptional<FVector> Dimensions, TOptional<FTransform> LocalTransform)
{
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
		return nullptr;
	}
	const FVector Dims = Dimensions.Get(FVector(100, 100, 100));
	if (!ValidatePositive(TEXT("dimensions.x"), Dims.X) || !ValidatePositive(TEXT("dimensions.y"), Dims.Y)
		|| !ValidatePositive(TEXT("dimensions.z"), Dims.Z))
	{
		return nullptr;
	}
	UStaticMesh* Mesh = LoadPrimitiveMesh(CubeAssetPath);
	if (!Mesh)
	{
		return nullptr;
	}
	const FBox Box = Mesh->GetBoundingBox();
	const FVector DefaultSize = Box.Max - Box.Min;
	const FVector Scale(Dims.X / DefaultSize.X, Dims.Y / DefaultSize.Y, Dims.Z / DefaultSize.Z);
	return AddStaticMeshComponent(Actor, Name, Mesh, Scale, LocalTransform);
}

UStaticMeshComponent* UPrimitiveToolset::AddSphere(
	AActor* Actor, const FString& Name, TOptional<float> Radius, TOptional<FTransform> LocalTransform)
{
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
		return nullptr;
	}
	const float R = Radius.Get(50.f);
	if (!ValidatePositive(TEXT("radius"), R))
	{
		return nullptr;
	}
	UStaticMesh* Mesh = LoadPrimitiveMesh(SphereAssetPath);
	if (!Mesh)
	{
		return nullptr;
	}
	const FBox Box = Mesh->GetBoundingBox();
	const double DefaultRadius = (Box.Max.X - Box.Min.X) / 2;
	const double S = R / DefaultRadius;
	return AddStaticMeshComponent(Actor, Name, Mesh, FVector(S, S, S), LocalTransform);
}

UStaticMeshComponent* UPrimitiveToolset::AddCylinder(
	AActor* Actor, const FString& Name, TOptional<float> Radius, TOptional<float> Height,
	TOptional<FTransform> LocalTransform)
{
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
		return nullptr;
	}
	const float R = Radius.Get(50.f);
	const float H = Height.Get(100.f);
	if (!ValidatePositive(TEXT("radius"), R) || !ValidatePositive(TEXT("height"), H))
	{
		return nullptr;
	}
	UStaticMesh* Mesh = LoadPrimitiveMesh(CylinderAssetPath);
	if (!Mesh)
	{
		return nullptr;
	}
	const FBox Box = Mesh->GetBoundingBox();
	const double DefaultRadius = (Box.Max.X - Box.Min.X) / 2;
	const double DefaultHeight = Box.Max.Z - Box.Min.Z;
	const FVector Scale(R / DefaultRadius, R / DefaultRadius, H / DefaultHeight);
	return AddStaticMeshComponent(Actor, Name, Mesh, Scale, LocalTransform);
}

UStaticMeshComponent* UPrimitiveToolset::AddCone(
	AActor* Actor, const FString& Name, TOptional<float> Radius, TOptional<float> Height,
	TOptional<FTransform> LocalTransform)
{
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
		return nullptr;
	}
	const float R = Radius.Get(50.f);
	const float H = Height.Get(100.f);
	if (!ValidatePositive(TEXT("radius"), R) || !ValidatePositive(TEXT("height"), H))
	{
		return nullptr;
	}
	UStaticMesh* Mesh = LoadPrimitiveMesh(ConeAssetPath);
	if (!Mesh)
	{
		return nullptr;
	}
	const FBox Box = Mesh->GetBoundingBox();
	const double DefaultRadius = (Box.Max.X - Box.Min.X) / 2;
	const double DefaultHeight = Box.Max.Z - Box.Min.Z;
	const FVector Scale(R / DefaultRadius, R / DefaultRadius, H / DefaultHeight);
	return AddStaticMeshComponent(Actor, Name, Mesh, Scale, LocalTransform);
}

bool UPrimitiveToolset::ValidatePositive(const FString& ParamName, double Value)
{
	if (Value <= 0)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("%s must be positive, got %g."), *ParamName, Value));
		return false;
	}
	return true;
}

UStaticMesh* UPrimitiveToolset::LoadPrimitiveMesh(const TCHAR* AssetPath)
{
	UStaticMesh* Mesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, AssetPath));
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to load %s."), AssetPath));
		return nullptr;
	}
	return Mesh;
}

UStaticMeshComponent* UPrimitiveToolset::AddStaticMeshComponent(
	AActor* Actor, const FString& Name, UStaticMesh* Mesh, const FVector& ParamScale,
	const TOptional<FTransform>& LocalTransform)
{
	FVector Ts = FVector::OneVector;
	if (LocalTransform.IsSet())
	{
		Ts = LocalTransform->GetScale3D();
		if (!ValidatePositive(TEXT("scale.x"), Ts.X) || !ValidatePositive(TEXT("scale.y"), Ts.Y)
			|| !ValidatePositive(TEXT("scale.z"), Ts.Z))
		{
			return nullptr;
		}
	}

	UActorComponent* Component = UE::EditorToolset::AddComponent(Actor, UStaticMeshComponent::StaticClass(), Name);
	if (!Component)
	{
		// AddComponent already raised.
		return nullptr;
	}
	UStaticMeshComponent* Smc = Cast<UStaticMeshComponent>(Component);
	if (!Smc)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Failed to add StaticMeshComponent to %s."), *Actor->GetActorLabel()));
		return nullptr;
	}

	Smc->Modify();
	Smc->SetStaticMesh(Mesh);
	if (LocalTransform.IsSet())
	{
		Smc->SetRelativeTransform(*LocalTransform, false, nullptr, ETeleportType::TeleportPhysics);
	}
	Smc->SetRelativeScale3D(FVector(ParamScale.X * Ts.X, ParamScale.Y * Ts.Y, ParamScale.Z * Ts.Z));
	return Smc;
}
