// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/MutablePrimitivePreview.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/MeshTransforms.h"
#include "FrameTypes.h"
#include "Generators/CapsuleGenerator.h"
#include "Generators/GridBoxMeshGenerator.h"
#include "Generators/SphereGenerator.h"
#include "MuR/PrimitiveExpr.h"
#include "OrientedBoxTypes.h"

namespace MutablePrimitivePreview_Internal
{
	using namespace UE::Geometry;
	using namespace UE::Mutable::Private;

	/** Tessellation of the curved primitives, matching the density the primitive outlines used to be drawn at. */
	constexpr int32 CircleSteps = 24;
	constexpr int32 ArcSteps = 7;

	/** Below this a primitive has no primitive to preview, and generating one would only produce a degenerate mesh. */
	constexpr float MinPrimitiveSize = UE_KINDA_SMALL_NUMBER;


	FDynamicMesh3 MakeBoxMesh(const FOrientedBox3d& Box)
	{
		FGridBoxMeshGenerator Generator;
		Generator.Box = Box;
		Generator.EdgeVertices = FIndex3i(2, 2, 2);
		Generator.Generate();

		return FDynamicMesh3(&Generator);
	}


	FDynamicMesh3 MakeSphereMesh(const FVector3f& Position, float Radius)
	{
		FSphereGenerator Generator;
		Generator.Radius = Radius;
		Generator.NumTheta = CircleSteps;
		Generator.NumPhi = 2 * ArcSteps - 1;
		Generator.Generate();

		FDynamicMesh3 Mesh(&Generator);
		MeshTransforms::Translate(Mesh, FVector(Position));

		return Mesh;
	}


	FDynamicMesh3 MakeCapsuleMesh(const FTransform& Transform, float Radius, float HalfHeight)
	{
		FCapsuleGenerator Generator;
		Generator.Radius = Radius;
		Generator.SegmentLength = 2.0 * HalfHeight;
		Generator.NumCircleSteps = CircleSteps;
		Generator.NumHemisphereArcSteps = ArcSteps;
		Generator.Generate();

		FDynamicMesh3 Mesh(&Generator);

		// The generator puts the start of the segment at the origin, while the primitive is centred on its position.
		MeshTransforms::Translate(Mesh, FVector(0.0, 0.0, -HalfHeight));
		MeshTransforms::ApplyTransform(Mesh, FTransformSRT3d(Transform));

		return Mesh;
	}


	FDynamicMesh3 MakePlaneMesh(const FVector3f& Position, const FVector3f& Normal, const FBox& UniverseBounds)
	{
		const FVector PlanePosition(Position);
		const FVector PlaneNormal = FVector(Normal).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);

		// The plane can sit far outside the universe box, so the reach has to cover that gap as well as the box.
		const double Reach = 2.0 * (UniverseBounds.GetSize().Length() + FVector::Distance(PlanePosition, UniverseBounds.GetCenter()) + 1.0);

		const FFrame3d SlabFrame(PlanePosition - PlaneNormal * Reach, -PlaneNormal);

		return MakeBoxMesh(FOrientedBox3d(SlabFrame, FVector3d(Reach, Reach, Reach)));
	}
}


void BuildPrimitiveMesh(const UE::Mutable::Private::FPrimitiveExpr& Primitive, const FBox& UniverseBounds, UE::Geometry::FDynamicMesh3& OutMesh)
{
	using namespace UE::Geometry;
	using namespace UE::Mutable::Private;
	using namespace MutablePrimitivePreview_Internal;

	OutMesh.Clear();

	if (Primitive.OpTree.Num() != 1 || !IsPrimitiveNode(Primitive.OpTree[0]))
	{
		return;
	}

	const FPrimitiveExpr::FOpTreeNode& Node = Primitive.OpTree[0];

	switch (GetPrimitiveType(Node))
	{
	case FPrimitiveExpr::EPrimitiveType::Plane:
		{
			const FPrimitiveExpr::FPlane& Plane = GetAsPlane(Node, Primitive.Primitives);

			OutMesh = MakePlaneMesh(Plane.Position, Plane.Normal, UniverseBounds);
			break;
		}

	case FPrimitiveExpr::EPrimitiveType::Sphere:
		{
			const FPrimitiveExpr::FSphere& Sphere = GetAsSphere(Node, Primitive.Primitives);
			if (Sphere.Radius < MinPrimitiveSize)
			{
				break;
			}

			OutMesh = MakeSphereMesh(Sphere.Position, Sphere.Radius);
			break;
		}

	case FPrimitiveExpr::EPrimitiveType::OrientedBox:
		{
			const FPrimitiveExpr::FOrientedBox& Box = GetAsOrinetedBox(Node, Primitive.Primitives);
			if (Box.Radius.GetMin() < MinPrimitiveSize)
			{
				break;
			}

			const FTransform Transform(FMatrix(Box.Transform));

			OutMesh = MakeBoxMesh(FOrientedBox3d(FFrame3d(Transform.GetTranslation(), Transform.GetRotation()), FVector3d(Box.Radius)));
			break;
		}

	case FPrimitiveExpr::EPrimitiveType::Capsule:
		{
			const FPrimitiveExpr::FCapsule& Capsule = GetAsCapsule(Node, Primitive.Primitives);
			if (Capsule.Radius < MinPrimitiveSize)
			{
				break;
			}

			OutMesh = MakeCapsuleMesh(FTransform(FMatrix(Capsule.Transform)), Capsule.Radius, FMath::Max(Capsule.HalfHeight, 0.0f));
			break;
		}

	default:
		unimplemented();
		break;
	}
}
