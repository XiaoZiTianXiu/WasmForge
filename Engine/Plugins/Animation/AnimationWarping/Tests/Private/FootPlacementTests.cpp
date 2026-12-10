// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BoneControllers/FootPlacementMath.h"
#include "Math/Matrix.h"
#include "Math/Plane.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/Vector.h"

#include "TestHarness.h"

namespace UE::AnimationWarping::Tests
{

TEST_CASE(
	"Animation::Warping::FootPlacement::PlaneIntersection::Regular",
	"[AnimationWarping][FootPlacement]")
{
	const FVector FootLocationWS(10.0, 20.0, 100.0);
	const FVector ApproachDirWS = -FVector::UpVector;
	const FPlane FloorPlaneWS(FVector(0.0, 0.0, 5.0), FVector::UpVector);

	const FVector Result = UE::Anim::FootPlacement::PointDirectionPlaneIntersection(FootLocationWS, ApproachDirWS, FloorPlaneWS);
	CAPTURE(Result.X, Result.Y, Result.Z);

	CHECK_FALSE(Result.ContainsNaN());
	CHECK(Result.Equals(FVector(10.0, 20.0, 5.0)));
}

TEST_CASE(
	"Animation::Warping::FootPlacement::PlaneIntersection::ApproachDirParallelToPlantPlane",
	"[AnimationWarping][FootPlacement]")
{
	// A mesh component rolled 90 degrees turns the component-space approach direction horizontal,
	// while a walkable trace hit still yields a world-up plant plane, as AlignPlantToGround sees it.
	const FTransform ComponentToWorld(FRotator(0.0, 0.0, 90.0), FVector(0.0, 0.0, 90.0));
	const FVector ApproachDirWS = ComponentToWorld.TransformVectorNoScale(-FVector::UpVector);
	const FPlane PlantPlaneWS(FVector::ZeroVector, FVector::UpVector);
	const FVector FootLocationWS(30.0, 15.0, 90.0);

	const FVector Result = UE::Anim::FootPlacement::PointDirectionPlaneIntersection(FootLocationWS, ApproachDirWS, PlantPlaneWS);
	CAPTURE(ApproachDirWS.X, ApproachDirWS.Y, ApproachDirWS.Z, Result.X, Result.Y, Result.Z);

	CHECK_FALSE(Result.ContainsNaN());
	CHECK(Result.Equals(FootLocationWS));
}

TEST_CASE(
	"Animation::Warping::FootPlacement::PlaneIntersection::ApproachDirExactlyPerpendicularToPlaneNormal",
	"[AnimationWarping][FootPlacement]")
{
	const FVector ApproachDirWS = -FVector::RightVector;
	const FPlane PlantPlaneWS(FVector::ZeroVector, FVector::UpVector);
	const FVector FootLocationWS(30.0, 15.0, 90.0);

	const FVector Result = UE::Anim::FootPlacement::PointDirectionPlaneIntersection(FootLocationWS, ApproachDirWS, PlantPlaneWS);
	CAPTURE(Result.X, Result.Y, Result.Z);

	CHECK_FALSE(Result.ContainsNaN());
	CHECK(Result.Equals(FootLocationWS));
}

TEST_CASE(
	"Animation::Warping::FootPlacement::PlaneIntersection::ZeroApproachDir",
	"[AnimationWarping][FootPlacement]")
{
	// FindPlantTraceImpact builds its fallback plane from the negated trace direction, so a zero
	// approach direction makes both the direction and the plane normal zero.
	const FVector TraceDirectionWS = FVector::ZeroVector;
	const FVector StartPositionWS(30.0, 15.0, 90.0);
	const FPlane FallbackPlaneWS(FVector(0.0, 0.0, 2.0), -TraceDirectionWS);

	const FVector Result = UE::Anim::FootPlacement::PointDirectionPlaneIntersection(StartPositionWS, TraceDirectionWS, FallbackPlaneWS);
	CAPTURE(Result.X, Result.Y, Result.Z);

	CHECK_FALSE(Result.ContainsNaN());
	CHECK(Result.Equals(StartPositionWS));
}

TEST_CASE(
	"Animation::Warping::FootPlacement::PlaneIntersection::ZeroScaleCollapsesPlantPlaneNormal",
	"[AnimationWarping][FootPlacement]")
{
	// GetPlantPlaneWS transforms the root-space plant plane by the scaled component matrix.
	// A zero scale on a horizontal axis maps the up normal to zero, leaving a plane with no normal.
	const FPlane PlantPlaneRS(FVector::UpVector, 0.0);
	const FTransform ComponentToWorld(FQuat::Identity, FVector::ZeroVector, FVector(0.0, 1.0, 1.0));
	const FPlane PlantPlaneWS = PlantPlaneRS.TransformBy(ComponentToWorld.ToMatrixWithScale());
	const FVector ApproachDirWS = ComponentToWorld.TransformVectorNoScale(-FVector::UpVector);
	const FVector FootLocationWS(0.0, 15.0, 90.0);

	const FVector Result = UE::Anim::FootPlacement::PointDirectionPlaneIntersection(FootLocationWS, ApproachDirWS, PlantPlaneWS);
	CAPTURE(PlantPlaneWS.X, PlantPlaneWS.Y, PlantPlaneWS.Z, Result.X, Result.Y, Result.Z);

	REQUIRE(PlantPlaneWS.GetNormal().IsNearlyZero());
	CHECK_FALSE(Result.ContainsNaN());
	CHECK(Result.Equals(FootLocationWS));
}

TEST_CASE(
	"Animation::Warping::FootPlacement::PlaneIntersection::ObliqueDirection",
	"[AnimationWarping][FootPlacement]")
{
	// The intersection follows the direction, not the plane normal, so the foot also moves along X.
	const FVector FootLocationWS(10.0, 20.0, 100.0);
	const FVector ApproachDirWS = FVector(1.0, 0.0, -1.0).GetSafeNormal();
	const FPlane FloorPlaneWS(FVector(0.0, 0.0, 5.0), FVector::UpVector);

	const FVector Result = UE::Anim::FootPlacement::PointDirectionPlaneIntersection(FootLocationWS, ApproachDirWS, FloorPlaneWS);
	CAPTURE(Result.X, Result.Y, Result.Z);

	CHECK_FALSE(Result.ContainsNaN());
	CHECK(Result.Equals(FVector(105.0, 20.0, 5.0)));
}

TEST_CASE(
	"Animation::Warping::FootPlacement::PlaneIntersection::PointBelowPlane",
	"[AnimationWarping][FootPlacement]")
{
	// A foot below rising ground is pushed back out against the approach direction.
	const FVector FootLocationWS(10.0, 20.0, -20.0);
	const FVector ApproachDirWS = -FVector::UpVector;
	const FPlane FloorPlaneWS(FVector(0.0, 0.0, 5.0), FVector::UpVector);

	const FVector Result = UE::Anim::FootPlacement::PointDirectionPlaneIntersection(FootLocationWS, ApproachDirWS, FloorPlaneWS);
	CAPTURE(Result.X, Result.Y, Result.Z);

	CHECK_FALSE(Result.ContainsNaN());
	CHECK(Result.Equals(FVector(10.0, 20.0, 5.0)));
}

TEST_CASE(
	"Animation::Warping::FootPlacement::PlaneIntersection::NearlyParallelWithinDelta",
	"[AnimationWarping][FootPlacement]")
{
	// A cosine of 1e-6 is inside UE_DELTA, where dividing by it would move the foot about 9e7 units away.
	const FVector ApproachDirWS = FVector(0.0, -1.0, -1e-6).GetSafeNormal();
	const FPlane PlantPlaneWS(FVector::ZeroVector, FVector::UpVector);
	const FVector FootLocationWS(30.0, 15.0, 90.0);

	const FVector Result = UE::Anim::FootPlacement::PointDirectionPlaneIntersection(FootLocationWS, ApproachDirWS, PlantPlaneWS);
	CAPTURE(ApproachDirWS.Z, Result.X, Result.Y, Result.Z);

	CHECK_FALSE(Result.ContainsNaN());
	CHECK(Result.Equals(FootLocationWS));
}

TEST_CASE(
	"Animation::Warping::FootPlacement::PlaneIntersection::DotEqualsDelta",
	"[AnimationWarping][FootPlacement]")
{
	// The dot product with the plane normal is exactly UE_DELTA, which is still treated as parallel.
	const FVector ApproachDirWS(0.0, -1.0, UE_DELTA);
	const FPlane PlantPlaneWS(FVector::ZeroVector, FVector::UpVector);
	const FVector FootLocationWS(30.0, 15.0, 90.0);

	const FVector Result = UE::Anim::FootPlacement::PointDirectionPlaneIntersection(FootLocationWS, ApproachDirWS, PlantPlaneWS);
	CAPTURE(Result.X, Result.Y, Result.Z);

	REQUIRE((ApproachDirWS | PlantPlaneWS) == UE_DELTA);
	CHECK_FALSE(Result.ContainsNaN());
	CHECK(Result.Equals(FootLocationWS));
}

TEST_CASE(
	"Animation::Warping::FootPlacement::PlaneIntersection::ShallowAngleAboveDelta",
	"[AnimationWarping][FootPlacement]")
{
	// A cosine of 1e-4 is outside UE_DELTA, so a slope this steep still gets the real intersection.
	const FVector ApproachDirWS = FVector(0.0, -1.0, -1e-4).GetSafeNormal();
	const FPlane PlantPlaneWS(FVector::ZeroVector, FVector::UpVector);
	const FVector FootLocationWS(0.0, 0.0, 0.01);

	const FVector Result = UE::Anim::FootPlacement::PointDirectionPlaneIntersection(FootLocationWS, ApproachDirWS, PlantPlaneWS);
	CAPTURE(ApproachDirWS.Z, Result.X, Result.Y, Result.Z);

	CHECK_FALSE(Result.ContainsNaN());
	CHECK(Result.Equals(FVector(0.0, -100.0, 0.0)));
}

} // namespace UE::AnimationWarping::Tests
