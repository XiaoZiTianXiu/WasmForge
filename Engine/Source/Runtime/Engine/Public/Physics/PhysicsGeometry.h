// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PhysicsEngine/AggregateGeom.h"
#include "Containers/ArrayView.h"

struct FKSphereElem;

class UBodySetup;

/** Helper struct for iterating over shapes in a body setup.*/
struct FBodySetupShapeIterator
{
	ENGINE_API FBodySetupShapeIterator();

private:
	FVector Scale3D;
	const FTransform& RelativeTM;

	float MinScaleAbs;
	float MinScale;
	FVector ShapeScale3DAbs;
	FVector ShapeScale3D;

	float ContactOffsetFactor;
	float MinContactOffset;
	float MaxContactOffset;

	bool bDoubleSidedTriMeshGeo;
};
