// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindProjectedAreaFit.h"

#include <limits>
#include "DynamicWindMeshAnalyzer.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "DynamicWindSkeletalData.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Shared/DynamicWindCommon.h"

namespace UE::DynamicWind::ProjectedAreaFitTests
{
namespace
{
	constexpr double TestSqrtTwo = 1.4142135623730950488;
	struct FTestTensor
	{
		double Values[6] = {};
	};

	double TestDot(const FTestTensor& A, const FTestTensor& B)
	{
		double Result = 0.0;
		for (int32 Index = 0; Index < 6; ++Index)
		{
			Result += A.Values[Index] * B.Values[Index];
		}
		return Result;
	}

	FTestTensor TestMakeBasis(const FVector3f& Direction)
	{
		const FVector3d Unit = FVector3d(Direction).GetSafeNormal();
		return {{Unit.X * Unit.X, Unit.Y * Unit.Y, Unit.Z * Unit.Z,
			TestSqrtTwo * Unit.X * Unit.Y, TestSqrtTwo * Unit.X * Unit.Z,
			TestSqrtTwo * Unit.Y * Unit.Z}};
	}

	FTestTensor TestGetShape(const FProjectedAreaFitResult& Result)
	{
		return {{Result.TensorDiagonal.X, Result.TensorDiagonal.Y, Result.TensorDiagonal.Z,
			TestSqrtTwo * Result.TensorOffDiagonal.X, TestSqrtTwo * Result.TensorOffDiagonal.Y,
			TestSqrtTwo * Result.TensorOffDiagonal.Z}};
	}
}
static bool IntersectTriangle(const FVector3d& Origin, const FVector3d& Direction,
	const FVector3d& A, const FVector3d& B, const FVector3d& C, double& OutDepth)
{
	const FVector3d Edge1 = B - A;
	const FVector3d Edge2 = C - A;
	const FVector3d P = FVector3d::CrossProduct(Direction, Edge2);
	const double Determinant = FVector3d::DotProduct(Edge1, P);
	if (FMath::Abs(Determinant) < 1.0e-12)
	{
		return false;
	}
	const FVector3d T = Origin - A;
	const double U = FVector3d::DotProduct(T, P) / Determinant;
	const FVector3d Q = FVector3d::CrossProduct(T, Edge1);
	const double V = FVector3d::DotProduct(Direction, Q) / Determinant;
	OutDepth = FVector3d::DotProduct(Edge2, Q) / Determinant;
	return U >= -1.0e-10 && V >= -1.0e-10 && U + V <= 1.0 + 1.0e-10 && OutDepth >= 0.0;
}

static double SampleSquareArea(const FVector3d* Vertices, const FVector3d& Direction)
{
	const FVector3d Helper = FMath::Abs(Direction.Z) < 0.9 ? FVector3d(0, 0, 1) : FVector3d(0, 1, 0);
	const FVector3d U = FVector3d::CrossProduct(Direction, Helper).GetSafeNormal();
	const FVector3d V = FVector3d::CrossProduct(Direction, U);
	double MinU = UE_BIG_NUMBER;
	double MinV = UE_BIG_NUMBER;
	double MaxU = -UE_BIG_NUMBER;
	double MaxV = -UE_BIG_NUMBER;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const double ProjectedU = FVector3d::DotProduct(Vertices[Index], U);
		const double ProjectedV = FVector3d::DotProduct(Vertices[Index], V);
		MinU = FMath::Min(MinU, ProjectedU);
		MaxU = FMath::Max(MaxU, ProjectedU);
		MinV = FMath::Min(MinV, ProjectedV);
		MaxV = FMath::Max(MaxV, ProjectedV);
	}
	constexpr int32 Resolution = 32;
	const double RayAreaM2 = (MaxU - MinU) * (MaxV - MinV) / (Resolution * Resolution);
	if (RayAreaM2 < 1.0e-14)
	{
		return 0.0;
	}
	int32 HitCount = 0;
	for (int32 Y = 0; Y < Resolution; ++Y)
	{
		for (int32 X = 0; X < Resolution; ++X)
		{
			const FVector3d Origin = U * FMath::Lerp(MinU, MaxU, (X + 0.5) / Resolution)
				+ V * FMath::Lerp(MinV, MaxV, (Y + 0.5) / Resolution) - Direction * 2.0;
			double Depth0 = 0.0;
			double Depth1 = 0.0;
			const bool bHit0 = IntersectTriangle(Origin, Direction, Vertices[0], Vertices[1], Vertices[2], Depth0);
			const bool bHit1 = IntersectTriangle(Origin, Direction, Vertices[0], Vertices[2], Vertices[3], Depth1);
			HitCount += bHit0 ? 1 : 0;
			// Both triangles belong to one sheet: a ray on their seam must not count twice.
			HitCount += bHit1 && (!bHit0 || FMath::Abs(Depth0 - Depth1) > 1.0e-8) ? 1 : 0;
		}
	}
	return HitCount * RayAreaM2;
}

static float UnpackHalf(uint32 Packed, uint32 Shift)
{
	FFloat16 Half;
	Half.Encoded = static_cast<uint16>((Packed >> Shift) & 0xffffu);
	return static_cast<float>(Half);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicWindOcclusionRayTest,
	"System.DynamicWind.Bake.OcclusionRay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDynamicWindOcclusionRayTest::RunTest(const FString& Parameters)
{
	using namespace UE::DynamicWind;
	const double LeafReceiverArea = 1.0;
	const double WoodReceiverArea = 1.0;
	const float RayAreaCm2 = 4.0f;
	TArray<double> Intercepted;
	TArray<double> Unshielded;
	auto TraceHits = [&](const TArray<FOcclusionRayHit>& Hits)
	{
		Intercepted.Init(0.0, 3);
		Unshielded.Init(0.0, 3);
		AccumulateOcclusionRayForTesting(Hits, RayAreaCm2, Intercepted, Unshielded);
	};

	const UDynamicWindSkeletalData* DefaultAsset = GetDefault<UDynamicWindSkeletalData>();
	TestEqual(TEXT("Asset leaf optical depth defaults to 0.4"), DefaultAsset->LeafOpticalDepth, 0.4f);
	TestEqual(TEXT("Analyzer and asset optical-depth defaults agree"),
		FMeshAnalyzerSettings().LeafOpticalDepth, DefaultAsset->ResolveLeafOpticalDepth());
	UDynamicWindSkeletalData* TestAsset = NewObject<UDynamicWindSkeletalData>();
	TestAsset->LeafOpticalDepth = -1.0f;
	TestEqual(TEXT("Negative leaf depth resolves to transparent"), TestAsset->ResolveLeafOpticalDepth(), 0.0f);
	TestAsset->LeafOpticalDepth = 0.8f;
	TestEqual(TEXT("Authored leaf depth is retained"), TestAsset->ResolveLeafOpticalDepth(), 0.8f);

	const float DefaultDepth = DefaultAsset->ResolveLeafOpticalDepth();
	TraceHits({{0.0f, 0, DefaultDepth}, {2.0f, 1, DefaultDepth}});
	TestTrue(TEXT("Default leaf depth transmits approximately 67 percent downstream"),
		FMath::IsNearlyEqual(Intercepted[1] / Unshielded[1], FMath::Exp(-0.4), 1.0e-6));
	TraceHits({{0.0f, 0, 0.0f}, {2.0f, 1, 0.0f}});
	TestEqual(TEXT("Zero leaf optical depth does not shelter rear receivers"), Intercepted[1], Unshielded[1]);
	TestEqual(TEXT("Zero optical depth retains projected receiver area"), Unshielded[0], double(RayAreaCm2));

	TraceHits({});
	TestEqual(TEXT("Empty ray has no intercepted area"), Intercepted[0], 0.0);
	TestEqual(TEXT("Empty ray has no reference area"), Unshielded[0], 0.0);

	TraceHits({{0.0f, 0, 1.0f}});
	TestEqual(TEXT("Isolated leaf receives full exposure"), Intercepted[0], Unshielded[0]);
	TestTrue(TEXT("Reference area includes ray area without receiver absorption"),
		FMath::IsNearlyEqual(Unshielded[0], RayAreaCm2 * LeafReceiverArea, 1.0e-6));

	TraceHits({{0.0f, 0, 8.0f}, {2.0f, 1, 1.0f}});
	TestTrue(TEXT("One wood obstacle attenuates the rear leaf"),
		FMath::IsNearlyEqual(Intercepted[1], RayAreaCm2 * LeafReceiverArea * FMath::Exp(-8.0), 1.0e-9));

	TraceHits({{0.0f, 0, 8.0f}, {2.0f, 1, 8.0f}, {4.0f, 2, 1.0f}});
	TestTrue(TEXT("Deeply shadowed leaf retains its reference area"),
		FMath::IsNearlyEqual(Unshielded[2], RayAreaCm2 * LeafReceiverArea, 1.0e-6));
	TestTrue(TEXT("Deeply shadowed leaf receives only transmitted loading"),
		FMath::IsNearlyEqual(Intercepted[2], RayAreaCm2 * LeafReceiverArea * FMath::Exp(-16.0), 1.0e-12));
	if (Unshielded[2] > 0.0)
	{
		const double Transmission = FMath::Clamp(Intercepted[2] / Unshielded[2], 1.0e-6, 1.0);
		TestEqual(TEXT("Deep shadow resolves to the optical-depth cap"),
			FMath::Clamp(-FMath::Loge(Transmission), 0.0, 5.0), 5.0);
	}

	TraceHits({{0.0f, 0, 8.0f}, {2.0f, 0, 8.0f}, {4.0f, 0, 1.0f}});
	TestTrue(TEXT("Same-owner layers behind opaque wood remain in the denominator"),
		FMath::IsNearlyEqual(Unshielded[0], RayAreaCm2 * (2.0 * WoodReceiverArea + LeafReceiverArea), 1.0e-6));

	TraceHits({{0.0f, 0, 1.0f, 0.5f, 0, false, true},
		{0.0f, 0, 1.0f, 0.5f, 0, false, false}, {2.0f, 1, 1.0f}});
	TestTrue(TEXT("Coincident half-area leaf faces form one physical sheet"),
		FMath::IsNearlyEqual(Unshielded[0], RayAreaCm2 * LeafReceiverArea, 1.0e-6));
	TestTrue(TEXT("Merged front and back attenuate only once"),
		FMath::IsNearlyEqual(Intercepted[1], RayAreaCm2 * LeafReceiverArea * FMath::Exp(-1.0), 1.0e-6));

	TraceHits({{0.0f, 0, 1.0f}, {0.0f, 0, 1.0f}});
	TestEqual(TEXT("Shared triangle edge counts one receiver face"), Unshielded[0], double(RayAreaCm2));
	TraceHits({{0.0f, 0, 1.0f}, {0.5f, 0, 1.0f}});
	TestEqual(TEXT("Nearby distinct leaves retain both receiver areas"), Unshielded[0], 2.0 * RayAreaCm2);
	TestTrue(TEXT("Nearby distinct leaves shelter each other"),
		FMath::IsNearlyEqual(Intercepted[0], RayAreaCm2 * (1.0 + FMath::Exp(-1.0)), 1.0e-6));

	TraceHits({{0.0f, 0, 8.0f, 1.0f, 0, true, true},
		{0.0005f, 0, 8.0f, 1.0f, 0, true, false}});
	TestEqual(TEXT("Thin wood entry and exit retain both reference faces"), Unshielded[0], 2.0 * RayAreaCm2);
	TestTrue(TEXT("Wood self-shadow is applied once to its back face"),
		FMath::IsNearlyEqual(Intercepted[0], RayAreaCm2 * (1.0 + FMath::Exp(-8.0)), 1.0e-6));

	TraceHits({{0.0f, 0, 1.0f, 1.0f, 0}, {0.0f, 0, 1.0f, 1.0f, 1}});
	TestTrue(TEXT("Different placements do not merge by owner alone"),
		FMath::IsNearlyEqual(Intercepted[0], RayAreaCm2 * (1.0 + FMath::Exp(-1.0)), 1.0e-6));
	TraceHits({{0.0f, INDEX_NONE, 8.0f}, {2.0f, 3, 8.0f}, {4.0f, 0, 1.0f}});
	TestEqual(TEXT("Invalid owners do not attenuate or write out of bounds"), Intercepted[0], Unshielded[0]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicWindProjectedAreaFitIntegrationTest,
	"System.DynamicWind.Bake.ProjectedAreaFitIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDynamicWindProjectedAreaFitIntegrationTest::RunTest(const FString& Parameters)
{
	using namespace UE::DynamicWind;
	using namespace UE::DynamicWind::ProjectedAreaFitTests;

	// A rotated one-square-meter sheet exercises every tensor coefficient, including cross terms.
	const FVector3d Normal = FVector3d(1, 2, 3).GetSafeNormal();
	const FVector3d SquareU = FVector3d::CrossProduct(Normal, FVector3d(0, 0, 1)).GetSafeNormal();
	const FVector3d SquareV = FVector3d::CrossProduct(Normal, SquareU);
	const FVector3d Vertices[] = {
		(-SquareU - SquareV) * 0.5, (SquareU - SquareV) * 0.5,
		(SquareU + SquareV) * 0.5, (-SquareU + SquareV) * 0.5
	};
	TArray<FVector3f> Directions;
	TArray<double> AreasM2;
	for (int32 Index = 0; Index < 64; ++Index)
	{
		const double Z = 1.0 - 2.0 * (Index + 0.5) / 64.0;
		const double Radius = FMath::Sqrt(1.0 - Z * Z);
		const double Phi = Index * UE_DOUBLE_PI * (3.0 - FMath::Sqrt(5.0));
		Directions.Add(FVector3f(Radius * FMath::Cos(Phi), Radius * FMath::Sin(Phi), Z));
	}
	const FVector3f Axes[] = { FVector3f(1, 0, 0), FVector3f(-1, 0, 0), FVector3f(0, 1, 0),
		FVector3f(0, -1, 0), FVector3f(0, 0, 1), FVector3f(0, 0, -1), FVector3f(Normal), FVector3f(SquareU) };
	Directions.Append(Axes, UE_ARRAY_COUNT(Axes));
	bool bRayAreasFinite = true;
	for (const FVector3f& Direction : Directions)
	{
		const double Area = SampleSquareArea(Vertices, FVector3d(Direction).GetSafeNormal());
		bRayAreasFinite &= FMath::IsFinite(Area) && Area >= 0.0;
		AreasM2.Add(Area);
	}
	TestTrue(TEXT("Ray samples are finite and nonnegative"), bRayAreasFinite);
	TestTrue(TEXT("Ray broadside area is one square meter"), FMath::Abs(SampleSquareArea(Vertices, Normal) - 1.0) <= 0.05);

	const FProjectedAreaFitResult Fit = FitProjectedAreaTensor(Directions, AreasM2);
	if (!TestTrue(TEXT("Ray-sampled square produces a valid fit"), Fit.bIsValid))
	{
		return false;
	}
	const bool bFitErrorsFinite = FMath::IsFinite(Fit.RelativeRmsError) && FMath::IsFinite(Fit.MaxRelativeError);
	TestTrue(TEXT("Fit residual diagnostics are finite"), bFitErrorsFinite);
	TestTrue(TEXT("Fit residual is within five percent of peak area"), Fit.MaxRelativeError <= 0.05f);
	FDynamicWindDirectionalArea Shape;
	Shape.TensorDiagonal = Fit.TensorDiagonal;
	Shape.TensorOffDiagonal = Fit.TensorOffDiagonal;
	const float BroadsideArea = Fit.AreaScaleM2 * Shape.EvaluateShape(FVector3f(Normal));
	TestTrue(TEXT("Fitted broadside area is one square meter"), FMath::IsFinite(BroadsideArea) && FMath::Abs(BroadsideArea - 1.0f) <= 0.05f);
	for (int32 Index = 0; Index <= 18; ++Index)
	{
		const double Tilt = Index * UE_DOUBLE_PI / 18.0;
		const FVector3f Direction(Normal * FMath::Cos(Tilt) + SquareU * FMath::Sin(Tilt));
		const float Predicted = Fit.AreaScaleM2 * Shape.EvaluateShape(Direction);
		const float Expected = FMath::Abs(FVector3f::DotProduct(FVector3f(Normal), Direction));
		const bool bHoldoutFinite = FMath::IsFinite(Predicted);
		TestTrue(FString::Printf(TEXT("Holdout tilt %d is finite and within five percent of peak"), Index),
			bHoldoutFinite && FMath::Abs(Predicted - Expected) <= 0.05f);
	}

	FDynamicWindMeshBoneData Baked;
	Baked.SubtreeDragArea = 0.471f * 1.0f;
	FDynamicWindProjectedAreaFit& BakedFit = Baked.SubtreeProjectedAreaFit;
	BakedFit.TensorDiagonal = Fit.TensorDiagonal;
	BakedFit.TensorOffDiagonal = Fit.TensorOffDiagonal;
	BakedFit.AreaScaleM2 = Fit.AreaScaleM2;
	BakedFit.RelativeRmsError = Fit.RelativeRmsError;
	BakedFit.MaxRelativeError = Fit.MaxRelativeError;
	BakedFit.bIsValid = Fit.bIsValid;
	BakedFit.bUsedRaySamples = true;
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes, true);
	Writer << Baked;
	Writer.Close();
	FDynamicWindMeshBoneData Loaded;
	FMemoryReader Reader(Bytes, true);
	Reader << Loaded;
	TestFalse(TEXT("Baked bone serialization has no archive errors"), Writer.IsError() || Reader.IsError());
	TestEqual(TEXT("Baked bone reader consumes complete payload"), Reader.Tell(), static_cast<int64>(Bytes.Num()));
	const FDynamicWindProjectedAreaFit& LoadedFit = Loaded.SubtreeProjectedAreaFit;
	TestEqual(TEXT("Roundtrip diagonal"), LoadedFit.TensorDiagonal, BakedFit.TensorDiagonal);
	TestEqual(TEXT("Roundtrip off-diagonal"), LoadedFit.TensorOffDiagonal, BakedFit.TensorOffDiagonal);
	TestEqual(TEXT("Roundtrip scale"), LoadedFit.AreaScaleM2, BakedFit.AreaScaleM2);
	TestEqual(TEXT("Roundtrip RMS error"), LoadedFit.RelativeRmsError, BakedFit.RelativeRmsError);
	TestEqual(TEXT("Roundtrip max error"), LoadedFit.MaxRelativeError, BakedFit.MaxRelativeError);
	TestEqual(TEXT("Roundtrip validity"), LoadedFit.bIsValid, BakedFit.bIsValid);
	TestEqual(TEXT("Roundtrip ray provenance"), LoadedFit.bUsedRaySamples, BakedFit.bUsedRaySamples);
	TestEqual(TEXT("Roundtrip subtree drag area"), Loaded.SubtreeDragArea, Baked.SubtreeDragArea);

	FDynamicWindBoneDirectionalData Packed = {};
	SetBoneDirectionalAerodynamics(Packed, LoadedFit.TensorDiagonal, LoadedFit.TensorOffDiagonal,
		FVector3f::ZeroVector, FVector3f::ZeroVector, FVector3f::ZeroVector);
	const float OcclusionSH[9] = {};
	SetBoneDirectionalOcclusionSH(Packed, OcclusionSH, LoadedFit.AreaScaleM2 / Loaded.SubtreeDragArea);
	const FVector3f PackedDiagonal(UnpackHalf(Packed.PackedDirectionalAero0.X, 0),
		UnpackHalf(Packed.PackedDirectionalAero0.X, 16), UnpackHalf(Packed.PackedDirectionalAero0.Y, 0));
	const FVector3f PackedOffDiagonal(UnpackHalf(Packed.PackedDirectionalAero0.Y, 16),
		UnpackHalf(Packed.PackedDirectionalAero0.Z, 0), UnpackHalf(Packed.PackedDirectionalAero0.Z, 16));
	const FVector3f D(Normal);
	// Evaluate the shader's unnormalized quadratic directly to retain half-rounding effects.
	const float Quadratic = D.X * D.X * PackedDiagonal.X + D.Y * D.Y * PackedDiagonal.Y
		+ D.Z * D.Z * PackedDiagonal.Z + 2.0f * (D.X * D.Y * PackedOffDiagonal.X
		+ D.X * D.Z * PackedOffDiagonal.Y + D.Y * D.Z * PackedOffDiagonal.Z);
	const float PackedRatio = UnpackHalf(Packed.PackedOcclusionSH1.X, 16);
	const float PackedArea = Loaded.SubtreeDragArea * PackedRatio * FMath::Sqrt(FMath::Max(Quadratic, 0.0f));
	const bool bPackedAreaFinite = FMath::IsFinite(PackedArea);
	TestTrue(TEXT("Packed broadside area remains one square meter"), bPackedAreaFinite && FMath::Abs(PackedArea - 1.0f) <= 0.05f);
	constexpr float WindResponseScale = 2.5f;
	FDynamicWindBoneData RuntimeBone = {};
	RuntimeBone.DragArea = Loaded.SubtreeDragArea * WindResponseScale;
	const float ResponseArea = RuntimeBone.DragArea * PackedRatio * FMath::Sqrt(FMath::Max(Quadratic, 0.0f));
	const bool bResponseFinite = FMath::IsFinite(ResponseArea);
	TestTrue(TEXT("Wind response is applied once, not canceled or squared"),
		bResponseFinite && FMath::Abs(ResponseArea - WindResponseScale) <= 0.05f * WindResponseScale);

	// Fitted diagonals change the old COP blend: this remains a convex axis-centroid approximation,
	// not an exact centroid for separated surfaces. Check the current shader weighting contract.
	const FVector3f Centers[] = { FVector3f(-2, 0, 1), FVector3f(3, 1, 0), FVector3f(0, -4, 2) };
	const FVector3f Weights = D * D * PackedDiagonal;
	const float WeightSum = Weights.X + Weights.Y + Weights.Z;
	const bool bWeightsConvex = !Weights.ContainsNaN() && Weights.X >= 0.0f
		&& Weights.Y >= 0.0f && Weights.Z >= 0.0f && WeightSum > 1.0e-6f;
	if (TestTrue(TEXT("Separated axis-centroid weights are finite and convex"), bWeightsConvex))
	{
		const FVector3f LocalCenter = (Centers[0] * Weights.X + Centers[1] * Weights.Y
			+ Centers[2] * Weights.Z) / WeightSum;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const float Minimum = FMath::Min3(Centers[0][Axis], Centers[1][Axis], Centers[2][Axis]);
			const float Maximum = FMath::Max3(Centers[0][Axis], Centers[1][Axis], Centers[2][Axis]);
			TestTrue(TEXT("Blended COP stays inside centroid bounds"), LocalCenter[Axis] >= Minimum && LocalCenter[Axis] <= Maximum);
		}
		// Use a fixed world-space wind direction and an asymmetric current-pose rotation. This
		// independently exercises world-to-bone direction conversion and bone-to-world COP conversion.
		const float CosYaw = FMath::Cos(0.7f);
		const float SinYaw = FMath::Sin(0.7f);
		const float CosPitch = FMath::Cos(0.4f);
		const float SinPitch = FMath::Sin(0.4f);
		const auto RotateLocalToWorld = [&](const FVector3f& Value)
		{
			return FVector3f(
				CosYaw * CosPitch * Value.X - SinYaw * Value.Y + CosYaw * SinPitch * Value.Z,
				SinYaw * CosPitch * Value.X + CosYaw * Value.Y + SinYaw * SinPitch * Value.Z,
				-SinPitch * Value.X + CosPitch * Value.Z);
		};
		const auto RotateWorldToLocal = [&](const FVector3f& Value)
		{
			return FVector3f(
				CosYaw * CosPitch * Value.X + SinYaw * CosPitch * Value.Y - SinPitch * Value.Z,
				-SinYaw * Value.X + CosYaw * Value.Y,
				CosYaw * SinPitch * Value.X + SinYaw * SinPitch * Value.Y + CosPitch * Value.Z);
		};
		const FVector3f WorldDirection = FVector3f(0.31f, -0.77f, 0.55f).GetSafeNormal();
		const FVector3f LocalDirection = RotateWorldToLocal(WorldDirection).GetSafeNormal();
		const FVector3f RotatedWeights = LocalDirection * LocalDirection * PackedDiagonal;
		const float RotatedWeightSum = RotatedWeights.X + RotatedWeights.Y + RotatedWeights.Z;
		const FVector3f LocalCenterFromWorldWind = (Centers[0] * RotatedWeights.X
			+ Centers[1] * RotatedWeights.Y + Centers[2] * RotatedWeights.Z) / RotatedWeightSum;
		const FVector3f WorldCenter = RotateLocalToWorld(LocalCenterFromWorldWind);
		const FVector3f WorldCenters[] =
		{
			RotateLocalToWorld(Centers[0]), RotateLocalToWorld(Centers[1]), RotateLocalToWorld(Centers[2])
		};
		const FVector3f ExpectedWorldCenter = (WorldCenters[0] * RotatedWeights.X
			+ WorldCenters[1] * RotatedWeights.Y + WorldCenters[2] * RotatedWeights.Z) / RotatedWeightSum;
		TestTrue(TEXT("Current rotation changes local wind direction"), !LocalDirection.Equals(WorldDirection, 1.0e-3f));
		TestTrue(TEXT("Axis-centroid COP converts from local to world space"),
			WorldCenter.Equals(ExpectedWorldCenter, 1.0e-5f));
		const FVector3f WrongUnrotatedCenter = LocalCenterFromWorldWind;
		TestTrue(TEXT("COP test distinguishes world-space and local-space results"),
			!WorldCenter.Equals(WrongUnrotatedCenter, 1.0e-3f));
	}
	return true;
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

namespace UE::DynamicWind
{
	

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicWindProjectedAreaFitTest,
		"System.DynamicWind.Bake.ProjectedAreaFit",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FDynamicWindProjectedAreaFitTest::RunTest(const FString& Parameters)
	{
		using namespace ProjectedAreaFitTests;
		TArray<FVector3f> Directions =
		{
			FVector3f(1.0f, 0.0f, 0.0f), FVector3f(0.0f, 1.0f, 0.0f), FVector3f(0.0f, 0.0f, 1.0f)
		};
		TArray<FVector3f> HeldOutDirections;
		for (int32 Index = 0; Index < 192; ++Index)
		{
			const double Z = 1.0 - 2.0 * (Index + 0.5) / 192.0;
			const double Radius = FMath::Sqrt(1.0 - Z * Z);
			const double Angle = Index * 2.399963229728653;
			Directions.Add(FVector3f(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), Z));
			HeldOutDirections.Add(FVector3f(Radius * FMath::Cos(Angle + 0.73), Radius * FMath::Sin(Angle + 0.73), Z));
		}

		auto Predict = [](const FProjectedAreaFitResult& Fit, const FVector3f& Direction)
		{
			return double(Fit.AreaScaleM2) * FMath::Sqrt(FMath::Max(0.0, TestDot(TestGetShape(Fit), TestMakeBasis(Direction))));
		};
		auto CheckShape = [&](const FProjectedAreaFitResult& Fit)
		{
			TestTrue(TEXT("Fit is valid"), Fit.bIsValid);
			TestTrue(TEXT("Shape has trace three"),
				FMath::Abs(Fit.TensorDiagonal.X + Fit.TensorDiagonal.Y + Fit.TensorDiagonal.Z - 3.0f) < 1.0e-6f);
			FTestTensor Shape = TestGetShape(Fit);
			TestTrue(TEXT("Returned float shape is PSD within eigensolver precision"),
				TestDot(Shape, TestMakeBasis(FVector3f(1.0f, 2.0f, 3.0f).GetSafeNormal())) >= 0.0);
			for (const FVector3f& Direction : HeldOutDirections)
			{
				TestTrue(TEXT("Held-out quadratic is nonnegative"), TestDot(TestGetShape(Fit), TestMakeBasis(Direction)) >= -1.0e-12);
			}
		};

		const FVector3f PlaneNormals[] =
		{
			FVector3f(1.0f, 0.0f, 0.0f), FVector3f(0.0f, 1.0f, 0.0f), FVector3f(0.0f, 0.0f, 1.0f),
			FVector3f(1.0f, 2.0f, -3.0f).GetSafeNormal(), FVector3f(-2.0f, 3.0f, 1.0f).GetSafeNormal()
		};
		TArray<double> Areas;
		for (const FVector3f& Normal : PlaneNormals)
		{
			const FVector3d UnitNormal = FVector3d(Normal).GetSafeNormal();
			Areas.Reset();
			for (const FVector3f& Direction : Directions)
			{
				Areas.Add(2.75 * FMath::Abs(FVector3d::DotProduct(UnitNormal, FVector3d(Direction).GetSafeNormal())));
			}
			const FProjectedAreaFitResult Fit = FitProjectedAreaTensor(Directions, Areas);
			CheckShape(Fit);
			TestTrue(TEXT("Plane fit has near-exact area RMS"), Fit.RelativeRmsError < 1.0e-4f);
			TestTrue(TEXT("Plane retains area scale without a sqrt-three gain"),
				FMath::Abs(double(Fit.AreaScaleM2) - 2.75 / FMath::Sqrt(3.0)) < 1.0e-5);
			for (const FVector3f& Direction : HeldOutDirections)
			{
				const double Expected = 2.75 * FMath::Abs(FVector3d::DotProduct(UnitNormal, FVector3d(Direction).GetSafeNormal()));
				TestTrue(TEXT("Rotated plane agrees on unseen directions"), FMath::Abs(Predict(Fit, Direction) - Expected) < 2.0e-3);
			}
			FProjectedAreaFitResult PackedFit = Fit;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				PackedFit.TensorDiagonal[Axis] = FFloat16(Fit.TensorDiagonal[Axis]).GetFloat();
				PackedFit.TensorOffDiagonal[Axis] = FFloat16(Fit.TensorOffDiagonal[Axis]).GetFloat();
			}
			// The existing shader clamps small negative quadratic values after FP16 packing.
			for (const FVector3f& Direction : HeldOutDirections)
			{
				const double Expected = 2.75 * FMath::Abs(FVector3d::DotProduct(UnitNormal, FVector3d(Direction).GetSafeNormal()));
				TestTrue(TEXT("FP16 shader projection has bounded absolute error"),
					FMath::Abs(Predict(PackedFit, Direction) - Expected) < 0.06);
			}

			const FVector3f Tangent = FVector3f::CrossProduct(Normal, FVector3f(0.37f, 0.58f, 0.71f)).GetSafeNormal();
			TestTrue(TEXT("Grazing plane remains effectively rank one"), Predict(Fit, Tangent) < 2.0e-3);
		}

		Areas.Init(0.37, Directions.Num());
		const FProjectedAreaFitResult Isotropic = FitProjectedAreaTensor(Directions, Areas);
		CheckShape(Isotropic);
		TestTrue(TEXT("Isotropic shape is identity"), Isotropic.TensorDiagonal.Equals(FVector3f(1.0f), 1.0e-6f));
		TestTrue(TEXT("Isotropic scale is measured area"), FMath::Abs(Isotropic.AreaScaleM2 - 0.37f) < 1.0e-6f);
		TestTrue(TEXT("Isotropic residual is zero within float precision"), Isotropic.MaxRelativeError < 1.0e-6f);

		for (int32 NormalCount = 2; NormalCount <= 3; ++NormalCount)
		{
			double TargetMean = 0.0;
			Areas.Reset();
			for (const FVector3f& Direction : Directions)
			{
				const FVector3d Unit = FVector3d(Direction).GetSafeNormal();
				const double Area = FMath::Abs(Unit.X) + FMath::Abs(Unit.Y) + (NormalCount == 3 ? FMath::Abs(Unit.Z) : 0.0);
				Areas.Add(Area);
				TargetMean += Area / Directions.Num();
			}
			const FProjectedAreaFitResult Mixed = FitProjectedAreaTensor(Directions, Areas);
			CheckShape(Mixed);
			TestTrue(TEXT("Orthogonal leaves are not exactly representable"), Mixed.RelativeRmsError > 0.01f);
			TestTrue(TEXT("Mixed fit area RMS is bounded"), Mixed.RelativeRmsError < 0.12f);
			TestTrue(TEXT("Mixed fit maximum area error is bounded"), Mixed.MaxRelativeError < 0.35f);
			double PredictedMean = 0.0;
			for (const FVector3f& Direction : Directions)
			{
				PredictedMean += Predict(Mixed, Direction) / Directions.Num();
			}
			TestTrue(TEXT("Mixed fit preserves mean projected area"), FMath::Abs(PredictedMean / TargetMean - 1.0) < 0.02);

			for (const double Multiplier : {1.0e-25, 1.0e25})
			{
				TArray<double> ScaledAreas = Areas;
				for (double& Area : ScaledAreas)
				{
					Area *= Multiplier;
				}
				const FProjectedAreaFitResult Scaled = FitProjectedAreaTensor(Directions, ScaledAreas);
				CheckShape(Scaled);
				TestTrue(TEXT("Scaling areas preserves tensor diagonal"), Scaled.TensorDiagonal.Equals(Mixed.TensorDiagonal, 1.0e-5f));
				TestTrue(TEXT("Scaling areas preserves tensor off diagonal"), Scaled.TensorOffDiagonal.Equals(Mixed.TensorOffDiagonal, 1.0e-5f));
				TestTrue(TEXT("Area scale is covariant"), FMath::Abs(double(Scaled.AreaScaleM2) / (double(Mixed.AreaScaleM2) * Multiplier) - 1.0) < 1.0e-5);
				TestTrue(TEXT("Normalized error is scale invariant"), FMath::Abs(Scaled.RelativeRmsError - Mixed.RelativeRmsError) < 1.0e-5f);
			}
		}

		TestFalse(TEXT("Empty inputs are invalid"), FitProjectedAreaTensor({}, {}).bIsValid);
		TestFalse(TEXT("Mismatched inputs are invalid"), FitProjectedAreaTensor(Directions, {}).bIsValid);
		Areas.Init(0.0, Directions.Num());
		const FProjectedAreaFitResult Zero = FitProjectedAreaTensor(Directions, Areas);
		TestFalse(TEXT("Zero area is invalid"), Zero.bIsValid);
		TestEqual(TEXT("Invalid scale is zero"), Zero.AreaScaleM2, 0.0f);
		TestTrue(TEXT("Invalid tensor is zero"), Zero.TensorDiagonal.IsZero() && Zero.TensorOffDiagonal.IsZero());
		for (const double InvalidArea : {-1.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
		{
			Areas.Init(1.0, Directions.Num());
			Areas[0] = InvalidArea;
			TestFalse(TEXT("Negative and nonfinite areas are invalid"), FitProjectedAreaTensor(Directions, Areas).bIsValid);
		}
		for (const double ExtremeArea : {1.0e-300, 1.0e300})
		{
			Areas.Init(ExtremeArea, Directions.Num());
			TestFalse(TEXT("Unrepresentable float scale is invalid"), FitProjectedAreaTensor(Directions, Areas).bIsValid);
		}
		Areas.Init(1.0, Directions.Num());
		for (const FVector3f InvalidDirection : {FVector3f::ZeroVector,
			FVector3f(std::numeric_limits<float>::infinity(), 0.0f, 0.0f),
			FVector3f(0.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f)})
		{
			TArray<FVector3f> InvalidDirections = Directions;
			InvalidDirections[0] = InvalidDirection;
			TestFalse(TEXT("Zero and nonfinite directions are invalid"), FitProjectedAreaTensor(InvalidDirections, Areas).bIsValid);
		}

		TArray<FVector3f> SingleDirection = {FVector3f(2.0f, 0.0f, 0.0f)};
		TArray<double> SingleArea = {4.0};
		const FProjectedAreaFitResult Sparse = FitProjectedAreaTensor(SingleDirection, SingleArea);
		CheckShape(Sparse);
		TestTrue(TEXT("Underdetermined fit normalizes its input direction"), FMath::Abs(Predict(Sparse, SingleDirection[0]) - 4.0) < 1.0e-6);
		return true;
	}
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
