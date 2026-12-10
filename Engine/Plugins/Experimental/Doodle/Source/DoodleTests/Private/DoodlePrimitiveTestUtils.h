// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ContainersFwd.h"
#include "Curve/GeneralPolygon2.h"
#include "HAL/Platform.h"
#include "Math/MathFwd.h"
#include "Math/Vector2D.h"
#include "Misc/NotNull.h"
#include "Templates/FunctionFwd.h"

class FAutomationTestBase;
struct FGuid;
struct FLinearColor;

namespace UE::Doodle
{

struct FArrow;
struct FBrushStyle;
struct FDoodleArrows;
struct FDoodleEllipses;
struct FDoodleFreeLines;
struct FDoodleLassos;
struct FDoodleLines;
struct FDoodleRectangles;
struct FDoodleTriangles;
struct FEllipse;
struct FFreeLine;
struct FGeometryOptions;
struct FLasso;
struct FLine;
struct FPrimitiveDesc;
struct FPrimitiveSceneTransform;
struct FRectangle;
struct FTriangle;

namespace Tests
{

/** Returns a reasonable count to use (e.g. for points) for a given key */
int32 CountFromKey(int32 InKey);

/** Returns a deterministic float for a given key */
void FromKey(float& Out, int32 InKey);

/** Returns a deterministic uint32 for a given key */
void FromKey(uint32& Out, int32 InKey);

/** Returns a deterministic color for a given key */
void FromKey(FLinearColor& Out, int32 InKey);

/** Returns a deterministic FVector2f for a given key */
void FromKey(FVector2f& Out, int32 InKey);

/** Returns the key used to make the given vector */
int32 ToKey(const FVector2f& In);

/** Returns a deterministic FBrushStyle for a given key */
void FromKey(FBrushStyle& Out, int32 InKey);

/** Returns a deterministic FPrimitiveDesc for a given key */
void FromKey(FPrimitiveDesc& Out, int32 InKey);

/** Returns a deterministic FPrimitiveSceneTransform for a given key */
void FromKey(FPrimitiveSceneTransform& Out, int32 InKey);

template<typename T>
T FromKey(int32 InKey)
{
	T Out;
	FromKey(Out, InKey);
	return Out;
}

/** Makes a deterministic line for a given key */
FLine MakeLine(int32 InKey);

/** Makes a deterministic free line for a given key */
FFreeLine MakeFreeLine(int32 InKey);

/** Makes a deterministic lasso for a given key */
FLasso MakeLasso(int32 InKey);

/** Makes a deterministic rectangle for a given key */
FRectangle MakeRectangle(int32 InKey);

/** Makes a deterministic ellipse for a given key */
FEllipse MakeEllipse(int32 InKey);

/** Makes a deterministic triangle for a given key */
FTriangle MakeTriangle(int32 InKey);

/** Makes a deterministic arrow for a given key */
FArrow MakeArrow(int32 InKey);

/** Makes multiple lines (valid and invalid) to test with */
FDoodleLines MakeLines();

/** Makes multiple free lines (valid and invalid) to test with */
FDoodleFreeLines MakeFreeLines();

/** Makes multiple lassos (valid and invalid, filled and unfilled) to test with */
FDoodleLassos MakeLassos();

/** Makes multiple rectangles (valid and invalid) to test with */
FDoodleRectangles MakeRectangles();

/** Makes multiple ellipses (valid and invalid) to test with */
FDoodleEllipses MakeEllipses();

/** Makes multiple triangles (valid and invalid) to test with */
FDoodleTriangles MakeTriangles();

/** Makes multiple arrows (valid and invalid) to test with */
FDoodleArrows MakeArrows();

/** Makes a single free line at the given stroke scale at each of its points */
FDoodleFreeLines MakeScaledFreeLine(TArray<FVector2f> InPoints, TArray<float> InStrokeScales, float InBrushSize);

/** Makes a single lasso at the given stroke scale at each of its points, with no fill */
FDoodleLassos MakeScaledLasso(TArray<FVector2f> InPoints, TArray<float> InStrokeScales, float InBrushSize);

/** Geometry built for primitives, to probe what it covers */
struct FBuiltGeometry
{
	TArray<FVector2f> Vertices;
	TArray<int32> Indices;

	bool Covers(const FVector2f& InPoint) const;
};

/** Builds the geometry of every given primitive and returns what got built */
FBuiltGeometry BuildGeometryData(const FDoodleFreeLines& InFreeLines, const FGeometryOptions& InOptions);
FBuiltGeometry BuildGeometryData(const FDoodleLassos& InLassos, const FGeometryOptions& InOptions);

/** Polygons covering what the triangles of the built geometry cover. Empty if their union fails. */
TArray<Geometry::FGeneralPolygon2d> GetCoveredPolygons(const FBuiltGeometry& InBuilt);

/** Polygons covering the ideal area of a stroke whose width varies along its points: the union of each segment's disk hull. Empty if the union fails. */
TArray<Geometry::FGeneralPolygon2d> MakeIdealStrokePolygons(TConstArrayView<FVector2f> InCenters, TConstArrayView<float> InRadii);

/** Thickness of the thickest part the first polygons cover and the second do not, as twice its area over its perimeter */
double GetDifferenceThickness(TConstArrayView<Geometry::FGeneralPolygon2d> InPolygons, TConstArrayView<Geometry::FGeneralPolygon2d> InSubtracted);

/** Widest sliver the built arcs leave against a true circle of any of the radii, plus room for float noise */
double GetArcSliverTolerance(TConstArrayView<float> InRadii);

#if WITH_DEV_AUTOMATION_TESTS

/** Gets the initial count of deterministic entries to add */
constexpr int32 GetInitialCount()
{
	return 7;
}
/** Gets the indices that should be removed for the test. Assumes container to remove the indices from has Num() matching GetInitialCount() */
TConstArrayView<int32> GetIndicesToRemove();

/** Gets the indices that would remain after the indices in GetIndicesToRemove() above are removed with no swap. Assumes container started with a Num() matching GetInitialCount() */
TConstArrayView<int32> GetRemoveSurvivingIndices();

/** Tests that all the arrays in the primitives SOA have the same number of elements. */
bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleLines& In, int32 InExpectedNum);
bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleFreeLines& In, int32 InExpectedNum);
bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleLassos& In, int32 InExpectedNum);
bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleEllipses& In, int32 InExpectedNum);
bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleRectangles& In, int32 InExpectedNum);
bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleTriangles& In, int32 InExpectedNum);
bool TestArrayCounts(TNotNull<FAutomationTestBase*> InTest, const FDoodleArrows& In, int32 InExpectedNum);

/** Tests that the entries at a given index match the data generated for the key at the given index */
bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleLines& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey);
bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleFreeLines& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey);
bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleLassos& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey);
bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleEllipses& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey);
bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleRectangles& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey);
bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleTriangles& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey);
bool TestCompareWithKey(TNotNull<FAutomationTestBase*> InTest, const FDoodleArrows& In, TConstArrayView<FGuid> InOriginalIds, TFunctionRef<int32(int32)> InGetKey);

#endif // WITH_DEV_AUTOMATION_TESTS

} // Tests
} // UE::Doodle
