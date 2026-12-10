// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "PrimitiveToolset.generated.h"

class AActor;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Provides tools for adding primitive geometry components to actors.
 */
UCLASS(BlueprintType, MinimalAPI)
class UPrimitiveToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Adds a cube-shaped StaticMeshComponent to an actor.
	 * @param Actor The actor to add the component to.
	 * @param Name The name of the new component.
	 * @param Dimensions The x, y, and z size of the cube. Defaults to (100, 100, 100).
	 * @param LocalTransform The transform of the component relative to the actor.
	 * @return The new StaticMeshComponent.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PrimitiveToolset")
	static UStaticMeshComponent* AddCube(
		AActor* Actor, const FString& Name, TOptional<FVector> Dimensions, TOptional<FTransform> LocalTransform);

	/**
	 * Adds a sphere-shaped StaticMeshComponent to an actor.
	 * @param Actor The actor to add the component to.
	 * @param Name The name of the new component.
	 * @param Radius The radius of the sphere. Defaults to 50.
	 * @param LocalTransform The transform of the component relative to the actor.
	 * @return The new StaticMeshComponent.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PrimitiveToolset")
	static UStaticMeshComponent* AddSphere(
		AActor* Actor, const FString& Name, TOptional<float> Radius, TOptional<FTransform> LocalTransform);

	/**
	 * Adds a cylinder-shaped StaticMeshComponent to an actor.
	 * @param Actor The actor to add the component to.
	 * @param Name The name of the new component.
	 * @param Radius The radius of the cylinder. Defaults to 50.
	 * @param Height The height of the cylinder. Defaults to 100.
	 * @param LocalTransform The transform of the component relative to the actor.
	 * @return The new StaticMeshComponent.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PrimitiveToolset")
	static UStaticMeshComponent* AddCylinder(
		AActor* Actor, const FString& Name, TOptional<float> Radius, TOptional<float> Height,
		TOptional<FTransform> LocalTransform);

	/**
	 * Adds a cone-shaped StaticMeshComponent to an actor.
	 * @param Actor The actor to add the component to.
	 * @param Name The name of the new component.
	 * @param Radius The radius of the cone base. Defaults to 50.
	 * @param Height The height of the cone. Defaults to 100.
	 * @param LocalTransform The transform of the component relative to the actor.
	 * @return The new StaticMeshComponent.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "PrimitiveToolset")
	static UStaticMeshComponent* AddCone(
		AActor* Actor, const FString& Name, TOptional<float> Radius, TOptional<float> Height,
		TOptional<FTransform> LocalTransform);

private:
	/** Returns false and raises if Value is not positive. */
	static bool ValidatePositive(const FString& ParamName, double Value);

	/** Loads a built-in primitive shape mesh asset, raising and returning null if it isn't a StaticMesh. */
	static UStaticMesh* LoadPrimitiveMesh(const TCHAR* AssetPath);

	/**
	 * Adds a StaticMeshComponent to Actor, applies Mesh, and combines ParamScale with
	 * LocalTransform's own scale (multiplicatively) as the component's final relative scale.
	 */
	static UStaticMeshComponent* AddStaticMeshComponent(
		AActor* Actor, const FString& Name, UStaticMesh* Mesh, const FVector& ParamScale,
		const TOptional<FTransform>& LocalTransform);

	friend class FPrimitiveToolsetSpec;
};
