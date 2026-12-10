// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimSequenceBoundsShapes.h"

#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "ReferenceSkeleton.h"

namespace UE::Anim::Private
{
	static constexpr uint16 InvalidCompactBoneIndex = 0xFFFF;

	// Matches SelectMinScale in KAggregateGeom.cpp: the component with the smallest magnitude, sign preserved.
	static float SelectMinScale(FVector3f Scale)
	{
		float Min = Scale.X;
		float AbsMin = FMath::Abs(Scale.X);

		if (FMath::Abs(Scale.Y) < AbsMin)
		{
			AbsMin = FMath::Abs(Scale.Y);
			Min = Scale.Y;
		}

		if (FMath::Abs(Scale.Z) < AbsMin)
		{
			Min = Scale.Z;
		}

		return Min;
	}

	static FTransform MakeElementTransform(const FAnimSequenceBoundsShape& Shape)
	{
		return FTransform(FQuat(Shape.LocalRotation), FVector(Shape.LocalCenter), FVector(Shape.LocalScale));
	}

	static FAnimSequenceBoundsShape MakeShape(const FKShapeElem& Elem, uint16 CompactBoneIndex, EAnimSequenceBoundsShapeType Type)
	{
		const FTransform ElemTransform = Elem.GetTransform();

		FAnimSequenceBoundsShape Shape;
		Shape.LocalRotation = FQuat4f(ElemTransform.GetRotation());
		Shape.LocalCenter = FVector3f(ElemTransform.GetTranslation());
		Shape.LocalScale = FVector3f(ElemTransform.GetScale3D());
		Shape.CompactBoneIndex = CompactBoneIndex;
		Shape.Type = Type;
		return Shape;
	}

	static bool HasUnsupportedElements(const FKAggregateGeom& AggGeom)
	{
		return !AggGeom.LevelSetElems.IsEmpty() ||
			!AggGeom.SkinnedLevelSetElems.IsEmpty() ||
			!AggGeom.MLLevelSetElems.IsEmpty() ||
			!AggGeom.SkinnedTriangleMeshElems.IsEmpty();
	}

	static int32 CountSupportedElements(const FKAggregateGeom& AggGeom)
	{
		return AggGeom.SphereElems.Num()
			+ AggGeom.BoxElems.Num()
			+ AggGeom.SphylElems.Num()
			+ AggGeom.TaperedCapsuleElems.Num()
			+ AggGeom.ConvexElems.Num();
	}

	static void AppendShapes(const FKAggregateGeom& AggGeom, uint16 CompactBoneIndex, TArray<FAnimSequenceBoundsShape>& OutShapes)
	{
		for (const FKSphereElem& Elem : AggGeom.SphereElems)
		{
			FAnimSequenceBoundsShape Shape = MakeShape(Elem, CompactBoneIndex, EAnimSequenceBoundsShapeType::Sphere);
			Shape.Radius0 = Elem.Radius;
			OutShapes.Add(Shape);
		}

		for (const FKBoxElem& Elem : AggGeom.BoxElems)
		{
			FAnimSequenceBoundsShape Shape = MakeShape(Elem, CompactBoneIndex, EAnimSequenceBoundsShapeType::Box);
			Shape.BoxDimensions = FVector3f(Elem.X, Elem.Y, Elem.Z);
			OutShapes.Add(Shape);
		}

		for (const FKSphylElem& Elem : AggGeom.SphylElems)
		{
			FAnimSequenceBoundsShape Shape = MakeShape(Elem, CompactBoneIndex, EAnimSequenceBoundsShapeType::Sphyl);
			Shape.Radius0 = Elem.Radius;
			Shape.Length = Elem.Length;
			OutShapes.Add(Shape);
		}

		for (const FKTaperedCapsuleElem& Elem : AggGeom.TaperedCapsuleElems)
		{
			FAnimSequenceBoundsShape Shape = MakeShape(Elem, CompactBoneIndex, EAnimSequenceBoundsShapeType::TaperedCapsule);
			Shape.Radius0 = Elem.Radius0;
			Shape.Radius1 = Elem.Radius1;
			Shape.Length = Elem.Length;
			Shape.Width = Elem.Width;
			OutShapes.Add(Shape);
		}

		for (const FKConvexElem& Elem : AggGeom.ConvexElems)
		{
			FAnimSequenceBoundsShape Shape = MakeShape(Elem, CompactBoneIndex, EAnimSequenceBoundsShapeType::Convex);
			Shape.ConvexMin = FVector3f(Elem.ElemBox.Min);
			Shape.ConvexMax = FVector3f(Elem.ElemBox.Max);
			OutShapes.Add(Shape);
		}
	}
}

bool BuildAnimSequenceBoundsShapes(
	const UPhysicsAsset& PhysicsAsset,
	const FReferenceSkeleton& RefSkeleton,
	TConstArrayView<uint16> MeshToCompact,
	TArray<FAnimSequenceBoundsShape>* OutShapes,
	int32& OutNumShapes)
{
	using namespace UE::Anim::Private;

	OutNumShapes = 0;
	if (OutShapes)
	{
		OutShapes->Reset();
	}

	// Validate every body before emitting anything, so a rejected LOD leaves no partial output.
	for (const int32 BodyIndex : PhysicsAsset.BoundsBodies)
	{
		if (!PhysicsAsset.SkeletalBodySetups.IsValidIndex(BodyIndex))
		{
			continue;
		}

		const USkeletalBodySetup* BodySetup = PhysicsAsset.SkeletalBodySetups[BodyIndex];
		if (!BodySetup)
		{
			continue;
		}

		if (HasUnsupportedElements(BodySetup->AggGeom))
		{
			OutNumShapes = 0;
			return false;
		}

		const int32 MeshBoneIndex = RefSkeleton.FindBoneIndex(BodySetup->BoneName);
		if (MeshBoneIndex == INDEX_NONE ||
			!MeshToCompact.IsValidIndex(MeshBoneIndex) ||
			MeshToCompact[MeshBoneIndex] == InvalidCompactBoneIndex)
		{
			OutNumShapes = 0;
			return false;
		}

		OutNumShapes += CountSupportedElements(BodySetup->AggGeom);
	}

	if (OutNumShapes == 0)
	{
		return false;
	}

	if (!OutShapes)
	{
		return true;
	}

	OutShapes->Reserve(OutNumShapes);

	for (const int32 BodyIndex : PhysicsAsset.BoundsBodies)
	{
		if (!PhysicsAsset.SkeletalBodySetups.IsValidIndex(BodyIndex))
		{
			continue;
		}

		const USkeletalBodySetup* BodySetup = PhysicsAsset.SkeletalBodySetups[BodyIndex];
		if (!BodySetup)
		{
			continue;
		}

		const int32 MeshBoneIndex = RefSkeleton.FindBoneIndex(BodySetup->BoneName);
		AppendShapes(BodySetup->AggGeom, MeshToCompact[MeshBoneIndex], *OutShapes);
	}

	return true;
}

FBox ComputeAnimSequenceBoundsShapeAABB(const FAnimSequenceBoundsShape& Shape, const FTransform& BoneTransform)
{
	using namespace UE::Anim::Private;

	const FVector3f Scale3D = FVector3f(BoneTransform.GetScale3D());
	FTransform BoneTM = BoneTransform;
	BoneTM.RemoveScaling();

	// Convex bakes the full scale vector into the bone transform instead of scaling the element.
	if (Shape.Type == EAnimSequenceBoundsShapeType::Convex)
	{
		const FBox ElemBox(FVector(Shape.ConvexMin), FVector(Shape.ConvexMax));
		const FTransform LocalToWorld = FTransform(FQuat::Identity, FVector::ZeroVector, FVector(Scale3D)) * BoneTM;
		return ElemBox.TransformBy(MakeElementTransform(Shape) * LocalToWorld);
	}

	const float Scale = SelectMinScale(Scale3D);

	FTransform ElemTM = MakeElementTransform(Shape);
	ElemTM.ScaleTranslation(FVector(Scale));
	ElemTM *= BoneTM;

	switch (Shape.Type)
	{
	case EAnimSequenceBoundsShapeType::Sphere:
	{
		const FVector3f Center(ElemTM.GetTranslation());
		const FVector3f Extent(Shape.Radius0 * Scale);
		return FBox(FVector(Center - Extent), FVector(Center + Extent));
	}

	case EAnimSequenceBoundsShapeType::Box:
	{
		const FVector3f Extent(
			0.5f * Scale * Shape.BoxDimensions.X,
			0.5f * Scale * Shape.BoxDimensions.Y,
			0.5f * Scale * Shape.BoxDimensions.Z);

		const FBox LocalBox(FVector(-Extent), FVector(Extent));
		return LocalBox.TransformBy(ElemTM);
	}

	case EAnimSequenceBoundsShapeType::Sphyl:
	{
		const FVector3f Center(ElemTM.GetLocation());
		const FVector3f Axis(ElemTM.GetScaledAxis(EAxis::Z));
		const FVector3f AbsAxis(FMath::Abs(Axis.X), FMath::Abs(Axis.Y), FMath::Abs(Axis.Z));
		const FVector3f AbsDist = (Scale * 0.5f * Shape.Length) * AbsAxis;
		const FVector3f Extent(Scale * Shape.Radius0);

		return FBox(FVector(Center - AbsDist - Extent), FVector(Center + AbsDist + Extent));
	}

	case EAnimSequenceBoundsShapeType::TaperedCapsule:
	{
		const FVector3f Center(ElemTM.GetLocation());
		const FVector3f Axis(ElemTM.GetScaledAxis(EAxis::Z));
		const FVector3f AbsAxis(FMath::Abs(Axis.X), FMath::Abs(Axis.Y), FMath::Abs(Axis.Z));
		const FVector3f AbsDist = (Scale * 0.5f * Shape.Length) * AbsAxis;

		const FVector3f ExtrudedAxis(ElemTM.GetScaledAxis(EAxis::X));
		const FVector3f AbsExtrudedAxis(FMath::Abs(ExtrudedAxis.X), FMath::Abs(ExtrudedAxis.Y), FMath::Abs(ExtrudedAxis.Z));
		const FVector3f AbsExtrudedDist = (Scale * 0.5f * Shape.Width) * AbsExtrudedAxis;

		const FVector3f MaxPos = Center + AbsDist + AbsExtrudedDist;
		const FVector3f MinPos = Center - AbsDist - AbsExtrudedDist;
		// The axes are absolute, so either end can face any direction. Keep both bounds conservative.
		const float RadiusExtent = Scale * FMath::Max(Shape.Radius0, Shape.Radius1);
		const FVector3f Extent(RadiusExtent);

		return FBox(FVector(MinPos - Extent), FVector(MaxPos + Extent));
	}

	default:
		break;
	}

	return FBox(ForceInit);
}
