// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/ListUtilityFunctions.h"
#include "GeometryScript/PointSetFunctions.h"
#include "GeometryScript/VectorMathFunctions.h"
#include "Misc/AutomationTest.h"

// Tests for UE-402039: point set and list functions must handle negative counts,
// out-of-range indices, out-of-range enum values and unset lists without fatal checks.

namespace UE::GeometryScriptTests::PointSetLocals
{

static TArray<FVector> MakeGridPoints(const int32 PointsPerSide)
{
	TArray<FVector> Points;
	for (int32 IndexX = 0; IndexX < PointsPerSide; ++IndexX)
	{
		for (int32 IndexY = 0; IndexY < PointsPerSide; ++IndexY)
		{
			Points.Add(FVector(IndexX * 10.0, IndexY * 10.0, 0.0));
		}
	}
	return Points;
}

} // namespace UE::GeometryScriptTests::PointSetLocals


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptPointSetInputValidationTest,
	"GeometryScript.PointSet.InputValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptPointSetInputValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::GeometryScriptTests::PointSetLocals;

	const TArray<FVector> Points = MakeGridPoints(4);

	// Negative cluster count, with and without points, for both init methods
	for (const EGeometryScriptInitKMeansMethod InitMethod : { EGeometryScriptInitKMeansMethod::UniformSpacing, EGeometryScriptInitKMeansMethod::Random })
	{
		FGeometryScriptPointClusteringOptions Options;
		Options.TargetNumClusters = -5;
		Options.InitializeMethod = InitMethod;

		TArray<int32> ClusterIndices;
		UGeometryScriptLibrary_PointSetSamplingFunctions::KMeansClusterToIDs(TArray<FVector>(), Options, ClusterIndices);
		UTEST_EQUAL("No clusters for no points", ClusterIndices.Num(), 0);

		UGeometryScriptLibrary_PointSetSamplingFunctions::KMeansClusterToIDs(Points, Options, ClusterIndices);
		UTEST_EQUAL("Each point got a cluster ID", ClusterIndices.Num(), Points.Num());
	}

	// Negative KeepNumPoints
	{
		FGeometryScriptPointPriorityOptions Options;
		FGeometryScriptIndexList Downsampled;
		UGeometryScriptLibrary_PointSetSamplingFunctions::DownsamplePoints(Points, Options, Downsampled, -3, nullptr);
		UTEST_EQUAL("Negative keep count keeps nothing", Downsampled.List->Num(), 0);
	}

	// More priority weights than points must not emit out-of-range indices
	{
		FGeometryScriptPointPriorityOptions Options;
		Options.bUniformSpacing = false;
		Options.OptionalPriorityWeights.Init(1.0f, Points.Num() * 2);

		FGeometryScriptIndexList Downsampled;
		UGeometryScriptLibrary_PointSetSamplingFunctions::DownsamplePoints(Points, Options, Downsampled, Points.Num(), nullptr);
		UTEST_EQUAL("All points kept", Downsampled.List->Num(), Points.Num());
		for (const int32 Index : *Downsampled.List)
		{
			UTEST_TRUE("Downsampled index is in range", Points.IsValidIndex(Index));
		}
	}

	// Out-of-range indices are skipped with a warning
	{
		AddExpectedMessage(TEXT("GetPointsFromIndexList: skipped"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		FGeometryScriptIndexList Indices;
		Indices.Reset(EGeometryScriptIndexType::Any);
		Indices.List->Append({ 0, 1, 999999, -1 });

		TArray<FVector> SelectedPoints;
		UGeometryScriptLibrary_PointSetSamplingFunctions::GetPointsFromIndexList(Points, Indices, SelectedPoints);
		UTEST_EQUAL("Only the valid indices were selected", SelectedPoints.Num(), 2);
	}

	// Empty points give an invalid box instead of a fatal check
	{
		const FBox Bounds = UGeometryScriptLibrary_PointSetSamplingFunctions::MakeBoundingBoxFromPoints(TArray<FVector>(), 10.0);
		UTEST_FALSE("Empty point set gives an invalid box", (bool)Bounds.IsValid);
	}

	// Out-of-range DropAxis enum byte
	{
		FGeometryScriptPointFlatteningOptions Options;
		Options.DropAxis = static_cast<EGeometryScriptAxis>(250);

		TArray<FVector> PointsIn3D;
		UGeometryScriptLibrary_PointSetSamplingFunctions::UnflattenPoints({ FVector2D(1, 2) }, PointsIn3D, Options, 5.0);
		UTEST_EQUAL("Unflatten produced a point", PointsIn3D.Num(), 1);
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptListUtilityNullStorageTest,
	"GeometryScript.Lists.NullStorage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptListUtilityNullStorageTest::RunTest(const FString& Parameters)
{
	// Duplicating never-filled lists must not dereference null storage
	{
		FGeometryScriptIndexList IndexDuplicate;
		UGeometryScriptLibrary_ListUtilityFunctions::DuplicateIndexList(FGeometryScriptIndexList(), IndexDuplicate);
		UTEST_TRUE("Index duplicate has storage", IndexDuplicate.List.IsValid());
		UTEST_EQUAL("Index duplicate is empty", IndexDuplicate.List->Num(), 0);

		FGeometryScriptScalarList ScalarDuplicate;
		UGeometryScriptLibrary_ListUtilityFunctions::DuplicateScalarList(FGeometryScriptScalarList(), ScalarDuplicate);
		UTEST_TRUE("Scalar duplicate has storage", ScalarDuplicate.List.IsValid());

		FGeometryScriptVectorList VectorDuplicate;
		UGeometryScriptLibrary_ListUtilityFunctions::DuplicateVectorList(FGeometryScriptVectorList(), VectorDuplicate);
		UTEST_TRUE("Vector duplicate has storage", VectorDuplicate.List.IsValid());

		FGeometryScriptUVList UVDuplicate;
		UGeometryScriptLibrary_ListUtilityFunctions::DuplicateUVList(FGeometryScriptUVList(), UVDuplicate);
		UTEST_TRUE("UV duplicate has storage", UVDuplicate.List.IsValid());

		FGeometryScriptColorList ColorDuplicate;
		UGeometryScriptLibrary_ListUtilityFunctions::DuplicateColorList(FGeometryScriptColorList(), ColorDuplicate);
		UTEST_TRUE("Color duplicate has storage", ColorDuplicate.List.IsValid());
	}

	// Failed vector math ops leave the output with valid (empty) storage
	{
		AddExpectedMessage(TEXT("VectorLength: VectorList is empty"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		AddExpectedMessage(TEXT("VectorDot: Vector lists have different sizes"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		const FGeometryScriptScalarList LengthResult = UGeometryScriptLibrary_VectorMathFunctions::VectorLength(FGeometryScriptVectorList());
		UTEST_TRUE("Unary op failure output has storage", LengthResult.List.IsValid());

		FGeometryScriptVectorList ShortList, LongList;
		ShortList.Reset();
		ShortList.List->Add(FVector::OneVector);
		LongList.Reset();
		LongList.List->Append({ FVector::OneVector, FVector::ZeroVector });
		const FGeometryScriptScalarList DotResult = UGeometryScriptLibrary_VectorMathFunctions::VectorDot(ShortList, LongList);
		UTEST_TRUE("Binary op failure output has storage", DotResult.List.IsValid());
		UTEST_EQUAL("Binary op failure output is empty", DotResult.List->Num(), 0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
