// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCO/MutablePrimitiveTypeUtils.h"

#include "MuCO/CustomizableObjectParameterTypeDefinitions.h"

#include "Math/RotationTranslationMatrix.h"

namespace PrimitiveUtils
{
	using namespace UE::Mutable::Private;

	FPrimitiveExpr MakePrimitiveExpr(const TInstancedStruct<FCustomizableObjectPrimitive>& Primitive)
	{
		if (!Primitive.GetScriptStruct() || !Primitive.GetMemory())
		{
			return MakeEmpty();
		}

		FPrimitiveExpr Result;
		FPrimitiveExpr::FPrimitiveUnion& Shape = Result.Primitives.AddDefaulted_GetRef();
		FPrimitiveExpr::EPrimitiveType PrimitiveType = FPrimitiveExpr::EPrimitiveType::Sphere;

		if (const FCustomizableObjectPlane* Plane = Primitive.GetPtr<const FCustomizableObjectPlane>())
		{
			PrimitiveType = FPrimitiveExpr::EPrimitiveType::Plane;
			Shape.Plane.Normal = Plane->Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
			Shape.Plane.Position = Plane->Position;
		}
		else if (const FCustomizableObjectSphere* Sphere = Primitive.GetPtr<const FCustomizableObjectSphere>())
		{
			PrimitiveType = FPrimitiveExpr::EPrimitiveType::Sphere;
			Shape.Sphere.Radius = FMath::Max(0.0f, Sphere->Radius);
			Shape.Sphere.Position = Sphere->Position;
		}
		else if (const FCustomizableObjectBox* Box = Primitive.GetPtr<const FCustomizableObjectBox>())
		{
			PrimitiveType = FPrimitiveExpr::EPrimitiveType::OrientedBox;
			Shape.OrientedBox.Radius = Box->Radius.ComponentMax(FVector3f::ZeroVector);
			Shape.OrientedBox.Transform = FRotationTranslationMatrix44f(Box->Rotation, Box->Position);
		}
		else if (const FCustomizableObjectCapsule* Capsule = Primitive.GetPtr<const FCustomizableObjectCapsule>())
		{
			PrimitiveType = FPrimitiveExpr::EPrimitiveType::Capsule;
			Shape.Capsule.HalfHeight = FMath::Max(0.0f, Capsule->HalfHeight);
			Shape.Capsule.Radius     = FMath::Max(0.0f, Capsule->Radius);
			Shape.Capsule.Transform  = FRotationTranslationMatrix44f(Capsule->Rotation, Capsule->Position);
		}
		else
		{
			return MakeEmpty();
		}

		// A primitive node is one with no operands. First operand slot indexes the primitive array instead.
		FPrimitiveExpr::FOpTreeNode& Root = Result.OpTree.AddDefaulted_GetRef();
		Root.NumOperants = 0;
		Root.OpTypeOrPrimitive.PrimitiveType = PrimitiveType;
		Root.Operants[0] = 0;
		Root.Operants[1] = 0;

		return Result;
	}
}
