// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RelativeBodyPhysicsHelpers.h"

#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"

const FKShapeElem* FRelativeBodyPhysHelpers::FindBodyShape(const UPhysicsAsset* PhysAsset, FName BoneName, int32 ShapeIdx)
{
	if (!PhysAsset)
	{
		return nullptr;
	}
	const int32 BodyIdx = PhysAsset->FindBodyIndex(BoneName);
	if (BodyIdx == INDEX_NONE || !PhysAsset->SkeletalBodySetups.IsValidIndex(BodyIdx) || !PhysAsset->SkeletalBodySetups[BodyIdx])
	{
		return nullptr;
	}
	return PhysAsset->SkeletalBodySetups[BodyIdx]->AggGeom.GetElement(ShapeIdx);
}

FVector FRelativeBodyPhysHelpers::CalcReferenceShapeScale3D(const FKShapeElem* ShapeElem)
{
	FVector ElementScale3D = FVector::OneVector;
	if (!ShapeElem)
	{
		return ElementScale3D;
	}
	
	switch (ShapeElem->GetShapeType())
	{
	case EAggCollisionShape::Sphere:
		{
			const FKSphereElem* SphereElem = static_cast<const FKSphereElem*>(ShapeElem);
			ElementScale3D = FVector(SphereElem->Radius);
			break;
		}
	case EAggCollisionShape::Box:
		{
			const FKBoxElem* BoxElem = static_cast<const FKBoxElem*>(ShapeElem);
			ElementScale3D = FVector(BoxElem->X, BoxElem->Y, BoxElem->Z);
			break;
		}
	case EAggCollisionShape::Sphyl:
		{
			const FKSphylElem* CapsuleElem = static_cast<const FKSphylElem*>(ShapeElem);
			ElementScale3D = FVector(CapsuleElem->Radius, CapsuleElem->Radius, CapsuleElem->Length * 0.5f + CapsuleElem->Radius);
			break;
		}
	case EAggCollisionShape::Convex:
	default:
		// Unsupported / unknown — leave at OneVector.
		break;
	}

	ensure(!ElementScale3D.IsNearlyZero());
	return ElementScale3D;
}

FTransform FRelativeBodyPhysHelpers::GetBodyTransform(const UPhysicsAsset* PhysAsset, FName BoneName, int32 ShapeIdx)
{
	const FKShapeElem* ShapeElem = FindBodyShape(PhysAsset, BoneName, ShapeIdx);
	return ShapeElem ? ShapeElem->GetTransform() : FTransform::Identity;
}

FQuat FRelativeBodyPhysHelpers::GetBodyRotation(const UPhysicsAsset* PhysAsset, FName BoneName, int32 ShapeIdx)
{
	return GetBodyTransform(PhysAsset, BoneName, ShapeIdx).GetRotation();
}

FVector FRelativeBodyPhysHelpers::GetBodyTranslation(const UPhysicsAsset* PhysAsset, FName BoneName, int32 ShapeIdx)
{
	return GetBodyTransform(PhysAsset, BoneName, ShapeIdx).GetTranslation();
}

FVector FRelativeBodyPhysHelpers::GetBodyOrientedScale(const UPhysicsAsset* PhysAsset, FName BoneName, int32 ShapeIdx)
{
	const FKShapeElem* ShapeElem = FindBodyShape(PhysAsset, BoneName, ShapeIdx);
	return ShapeElem ? CalcReferenceShapeScale3D(ShapeElem) : FVector::OneVector;
}
