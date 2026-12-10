// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/OpPrimitiveExprTransform.h"

#include "Math/Matrix.h"
#include "Containers/BitArray.h"
#include "Math/RotationMatrix.h"

namespace UE::Mutable::Private
{
	EPrimitiveTransformError OpPrimitiveExprTransformGetSanitizedTransform(const FMatrix44f& InMatrix, FTransform3f& OutTransform)
	{
		OutTransform = FTransform3f(InMatrix);

		if (!OutTransform.IsValid())
		{
			OutTransform = FTransform3f::Identity;
			return EPrimitiveTransformError::InvalidValues;
		}

		const FVector3f ScaleVector = OutTransform.GetScale3D();
		FVector3f AbsScale = ScaleVector.GetAbs();

		// Prevent zero scale, add a small value in this case to prevent division by zero when computing inverses.
		if (AbsScale.GetMax() < UE_SMALL_NUMBER)
		{
			FVector3f UniformScaleVector = ScaleVector.GetSignVector() * UE_SMALL_NUMBER;
			OutTransform.SetScale3D(UniformScaleVector);
		}

		if (!FMath::IsNearlyEqual(AbsScale.GetMin(), AbsScale.GetMax(), UE_KINDA_SMALL_NUMBER))
		{	
			FVector3f UniformScaleVector = ScaleVector.GetSignVector() * AbsScale.GetMax();
			OutTransform.SetScale3D(UniformScaleVector);

			return EPrimitiveTransformError::NonUniformScale;
		}

		return EPrimitiveTransformError::None;
	}

	void OpPrimitiveExprTransform(TNotNull<FPrimitiveExpr*> Expr, const FTransform3f& Transform)
	{
		check(Transform.IsValid());
		check(FMath::IsNearlyEqual(Transform.GetScale3D().GetAbs().GetMin(), Transform.GetScale3D().GetAbs().GetMax(), UE_KINDA_SMALL_NUMBER));
		
		FVector3f InputScale = Transform.GetScale3D();
		const float RadiusScale = InputScale.GetAbs().GetMax();

		// Apply the same scale magnitude to positions and dimensions, retaining axis reflections.
		const FVector3f Scale = InputScale.GetSignVector() * RadiusScale;

		TBitArray<> TransformedPrimitives(false, Expr->Primitives.Num());

		for (FPrimitiveExpr::FOpTreeNode& Op : Expr->OpTree)
		{
			if (!IsPrimitiveNode(Op))
			{
				continue;
			}

			// Multiple leaves may reference the same primitive storage.
			const int32 PrimitiveIndex = Op.Operants[0];
			check(Expr->Primitives.IsValidIndex(PrimitiveIndex));

			if (TransformedPrimitives[PrimitiveIndex])
			{
				continue;
			}

			TransformedPrimitives[PrimitiveIndex] = true;

			switch (GetPrimitiveType(Op))
			{
				case FPrimitiveExpr::EPrimitiveType::Plane:
				{
					FPrimitiveExpr::FPlane& Plane = GetAsPlane(Op, MakeArrayView(Expr->Primitives));
					Plane.Position = Transform.TransformPosition(Plane.Position);

					// Inverse transpose.
					const FVector3d Normal = FVector3d(Plane.Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector)) / FVector3d(Scale);
					Plane.Normal = Transform.GetRotation().RotateVector(FVector3f(Normal.GetSafeNormal(0.0)));
					Plane.Normal.Normalize();

					break;
				}
				case FPrimitiveExpr::EPrimitiveType::Sphere:
				{
					FPrimitiveExpr::FSphere& Sphere = GetAsSphere(Op, MakeArrayView(Expr->Primitives));
					Sphere.Position = Transform.TransformPosition(Sphere.Position);
					Sphere.Radius *= RadiusScale;

					break;
				}
				case FPrimitiveExpr::EPrimitiveType::OrientedBox:
				{
					FPrimitiveExpr::FOrientedBox& Box = GetAsOrinetedBox(Op, MakeArrayView(Expr->Primitives));
					const FVector3f X = Transform.TransformVector(Box.Transform.GetScaledAxis(EAxis::X));
					const FVector3f Y = Transform.TransformVector(Box.Transform.GetScaledAxis(EAxis::Y));
					const FVector3f Z = Transform.TransformVector(Box.Transform.GetScaledAxis(EAxis::Z));

					// Uniform scale preserves orthogonal axes, including reflections.
					FMatrix44f Frame = FRotationMatrix44f::MakeFromXY(
						FVector3f(FVector3d(X).GetSafeNormal(0.0)),
						FVector3f(FVector3d(Y).GetSafeNormal(0.0)));

					Frame.SetOrigin(Transform.TransformPosition(Box.Transform.GetOrigin()));

					Box.Radius *= FVector3f(FVector3f(X).Length(), FVector3f(Y).Length(), FVector3f(Z).Length());

					Box.Transform = Frame;

					break;
				}
				case FPrimitiveExpr::EPrimitiveType::Capsule:
				{
					FPrimitiveExpr::FCapsule& Capsule = GetAsCapsule(Op, MakeArrayView(Expr->Primitives));

					const FVector3f Axis = Transform.TransformVector(Capsule.Transform.GetScaledAxis(EAxis::Z));
					const FVector3f Center = Transform.TransformPosition(Capsule.Transform.GetOrigin());

					Capsule.HalfHeight *= Axis.Length();
					Capsule.Radius *= RadiusScale;
					Capsule.Transform = FRotationMatrix44f::MakeFromZ(FVector3f(FVector3d(Axis).GetSafeNormal(0.0)));
					Capsule.Transform.SetOrigin(Center);

					break;
				}
				default:
				{
					unimplemented();
					break;
				}
			}
		}
	}
}
