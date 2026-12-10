// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// =============================================================================
// PCG Find Closest Point On Spline Element Tests
//
// Tests for UPCGFindClosestPointOnSplineSettings
// (Engine/Plugins/PCG/Source/PCG/Private/Elements/PCGFindClosestPointOnSpline.cpp).
//
// The element takes Point data ("In") + Spline data ("Spline"), and for each point finds the
// closest point on the spline. The output duplicates the input points (keeping their original
// properties/attributes) and adds three attributes: InputKey, Alpha (progression in [0,1]) and
// Location (world position of the closest point). Optionally it copies the spline's attributes
// onto each point, interpolated at the closest input key.
//
// Tests use simple Linear splines along +X so the closest-point geometry is hand-computable.
//
// Test summary:
//
// Geometry / outputs:
//  - ProjectsPointsOntoSpline:     off-axis points project to their perpendicular foot on the spline.
//  - AlphaSpansZeroToOne:          start/middle/end points give Alpha 0 / 0.5 / 1.
//  - AlphaIsSegmentUniform:        REGRESSION sentinel — alpha is segment-uniform, not arc-length.
//  - PreservesInputPointsAndAttrs: output keeps the original transforms and a pre-existing attribute.
//  - CustomAttributeNames:         the three output attribute names are configurable.
//
// Pairing / cardinality:
//  - SingleSplineBroadcast:        one spline applied to multiple point data -> one output each.
//  - MismatchedCardinality_Errors: N point data vs M(!=1,!=N) spline data logs an error.
//  - NoSpline_ForwardsInput:       empty spline pin forwards the input points unchanged.
//
// Copy attributes:
//  - CopyAttributesFromSpline:     a control-point Width attribute is interpolated onto the points.
// =============================================================================

#include "PCGTestsCommon.h"

#include "PCGCommon.h"
#include "PCGContext.h"
#include "Components/SplineComponent.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGSplineData.h"
#include "Elements/PCGFindClosestPointOnSpline.h"
#include "Metadata/PCGAttributePropertySelector.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttribute.h"
#include "Metadata/Accessors/PCGAttributeAccessorHelpers.h"

#include "Math/UnrealMathUtility.h"

#include <catch2/catch_test_macros.hpp>

#include "TestHarness.h"

class FPCGFindClosestPointOnSplineTest : public PCGTests::FPCGSingleElementBaseTest<UPCGFindClosestPointOnSplineSettings>
{
public:
	// Mirrors PCGFindClosestPointOnSplineConstants::SplineLabel (private to the .cpp).
	inline static const FName SplineInputLabel = TEXT("Spline");

	/** Point data with one point per location (Z kept as given). */
	UPCGBasePointData* MakePointData(const TArray<FVector>& Locations)
	{
		UPCGBasePointData* PointData = CreatePointData();
		PointData->SetNumPoints(Locations.Num());
		PointData->AllocateProperties(EPCGPointNativeProperties::Transform);

		TPCGValueRange<FTransform> Transforms = PointData->GetTransformValueRange();
		for (int32 i = 0; i < Locations.Num(); ++i)
		{
			Transforms[i] = FTransform(Locations[i]);
		}
		return PointData;
	}

	/** Linear spline with one control point per location, input keys 0..N-1. */
	UPCGSplineData* MakeLinearSpline(const TArray<FVector>& ControlPoints, bool bClosedLoop = false)
	{
		TArray<FSplinePoint> SplinePoints;
		SplinePoints.Reserve(ControlPoints.Num());
		for (int32 i = 0; i < ControlPoints.Num(); ++i)
		{
			SplinePoints.Emplace_GetRef(static_cast<float>(i), ControlPoints[i]).Type = ESplinePointType::Linear;
		}

		UPCGSplineData* SplineData = NewObject<UPCGSplineData>();
		SplineData->Initialize(SplinePoints, bClosedLoop, FTransform::Identity);
		return SplineData;
	}

	/** Add an interpolatable per-control-point attribute to a spline (Elements domain). */
	void SetSplineControlPointAttribute(UPCGSplineData* SplineData, FName AttributeName, const TArray<double>& Values)
	{
		SplineData->MutableMetadata()->CreateAttribute<double>(AttributeName, /*DefaultValue=*/0.0, /*bAllowsInterpolation=*/true, /*bOverrideParent=*/false);

		const FPCGAttributePropertySelector Selector = FPCGAttributePropertySelector::CreateAttributeSelector(AttributeName);
		const TUniquePtr<IPCGAttributeAccessor> Accessor = PCGAttributeAccessorHelpers::CreateAccessor(SplineData, Selector);
		const TUniquePtr<IPCGAttributeAccessorKeys> Keys = PCGAttributeAccessorHelpers::CreateKeys(SplineData, Selector);
		REQUIRE(Accessor.IsValid());
		REQUIRE(Keys.IsValid());
		REQUIRE(Accessor->SetRange<double>(Values, 0, *Keys));
	}

	/** Add a deterministic per-point double attribute to point data. */
	void AddPointDoubleAttribute(UPCGBasePointData* PointData, FName AttributeName, const TArray<double>& Values)
	{
		PointData->AllocateProperties(EPCGPointNativeProperties::MetadataEntry);
		UPCGMetadata* Metadata = PointData->MutableMetadata();
		FPCGMetadataAttribute<double>* Attribute = Metadata->CreateAttribute<double>(AttributeName, /*DefaultValue=*/0.0, /*bAllowsInterpolation=*/false, /*bOverrideParent=*/false);
		REQUIRE(Attribute);

		TPCGValueRange<PCGMetadataEntryKey> Entries = PointData->GetMetadataEntryValueRange();
		for (int32 i = 0; i < Values.Num(); ++i)
		{
			Metadata->InitializeOnSet(Entries[i]);
			Attribute->SetValue(Entries[i], Values[i]);
		}
	}

	void AddPointInput(UPCGBasePointData* PointData)
	{
		FPCGTaggedData& Tagged = InputData.TaggedData.Emplace_GetRef();
		Tagged.Data = PointData;
		Tagged.Pin = PCGPinConstants::DefaultInputLabel;
	}

	void AddSplineInput(UPCGSplineData* SplineData)
	{
		FPCGTaggedData& Tagged = InputData.TaggedData.Emplace_GetRef();
		Tagged.Data = SplineData;
		Tagged.Pin = SplineInputLabel;
	}

	TArray<FPCGTaggedData> GetOutputs() const
	{
		return Context->OutputData.GetInputsByPin(PCGPinConstants::DefaultOutputLabel);
	}

	const UPCGBasePointData* GetSingleOutput() const
	{
		const TArray<FPCGTaggedData> Outputs = GetOutputs();
		if (Outputs.Num() != 1)
		{
			return nullptr;
		}
		return Cast<UPCGBasePointData>(Outputs[0].Data);
	}

	template <typename T>
	TArray<T> ReadAttribute(const UPCGData* Data, FName AttributeName) const
	{
		TArray<T> Result;
		const FPCGAttributePropertySelector Selector = FPCGAttributePropertySelector::CreateAttributeSelector(AttributeName);
		const TUniquePtr<const IPCGAttributeAccessor> Accessor = PCGAttributeAccessorHelpers::CreateConstAccessor(Data, Selector);
		const TUniquePtr<const IPCGAttributeAccessorKeys> Keys = PCGAttributeAccessorHelpers::CreateConstKeys(Data, Selector);
		if (!Accessor.IsValid() || !Keys.IsValid())
		{
			return Result;
		}
		Result.SetNumUninitialized(Keys->GetNum());
		Accessor->GetRange<T>(Result, 0, *Keys);
		return Result;
	}

	bool HasAttribute(const UPCGData* Data, FName AttributeName) const
	{
		const FPCGAttributePropertySelector Selector = FPCGAttributePropertySelector::CreateAttributeSelector(AttributeName);
		return PCGAttributeAccessorHelpers::CreateConstAccessor(Data, Selector).IsValid();
	}
};

/**
 * Off-axis points project to the perpendicular foot on a straight spline (Z untouched here since the
 * spline lives on Z=0). A spline from (0,0,0)->(1000,0,0): a point at (250,100,0) projects to (250,0,0)
 * at input key 0.25, alpha 0.25 (single segment).
 */
TEST_CASE_METHOD(FPCGFindClosestPointOnSplineTest, "PCG::FindClosestPointOnSpline::ProjectsPointsOntoSpline", "[PCG][FindClosestPointOnSpline]")
{
	AddPointInput(MakePointData({ FVector(250.0, 100.0, 0.0), FVector(750.0, -50.0, 0.0) }));
	AddSplineInput(MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) }));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() == 2);

	const TArray<FVector> Locations = ReadAttribute<FVector>(OutData, TEXT("Location"));
	const TArray<float> InputKeys = ReadAttribute<float>(OutData, TEXT("InputKey"));
	const TArray<float> Alphas = ReadAttribute<float>(OutData, TEXT("Alpha"));
	REQUIRE(Locations.Num() == 2);
	REQUIRE(InputKeys.Num() == 2);
	REQUIRE(Alphas.Num() == 2);

	CHECK(Locations[0].Equals(FVector(250.0, 0.0, 0.0)));
	CHECK(Locations[1].Equals(FVector(750.0, 0.0, 0.0)));
	CHECK(FMath::IsNearlyEqual(InputKeys[0], 0.25f));
	CHECK(FMath::IsNearlyEqual(InputKeys[1], 0.75f));
	CHECK(FMath::IsNearlyEqual(Alphas[0], 0.25f));
	CHECK(FMath::IsNearlyEqual(Alphas[1], 0.75f));
}

/**
 * 3 control points at x = 0, 1000, 3000 (keys 0,1,2 -> 2 segments). Points near the start, the middle
 * control point and the end give alpha 0, 0.5 and 1 respectively.
 */
TEST_CASE_METHOD(FPCGFindClosestPointOnSplineTest, "PCG::FindClosestPointOnSpline::AlphaSpansZeroToOne", "[PCG][FindClosestPointOnSpline]")
{
	AddPointInput(MakePointData({ FVector(0.0, 50.0, 0.0), FVector(1000.0, 50.0, 0.0), FVector(3000.0, 50.0, 0.0) }));
	AddSplineInput(MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0), FVector(3000.0, 0.0, 0.0) }));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);

	const TArray<float> Alphas = ReadAttribute<float>(OutData, TEXT("Alpha"));
	REQUIRE(Alphas.Num() == 3);
	CHECK(FMath::IsNearlyEqual(Alphas[0], 0.0f, /*Tolerance=*/0.02f));
	CHECK(FMath::IsNearlyEqual(Alphas[1], 0.5f, /*Tolerance=*/0.02f));
	CHECK(FMath::IsNearlyEqual(Alphas[2], 1.0f, /*Tolerance=*/0.02f));
}

/**
 * REGRESSION sentinel for the segment-uniform alpha definition. On the spline x = 0,1000,3000 the two
 * segments span unequal world lengths (1000 and 2000) but each owns an equal half of the [0,1] alpha
 * range. A point at x=2000 sits at the middle of the *second* segment, so alpha must be 0.75 (segment
 * uniform), NOT 2000/3000 = 0.667 (arc-length). If someone reverts alpha to a distance-based measure
 * this fails.
 */
TEST_CASE_METHOD(FPCGFindClosestPointOnSplineTest, "PCG::FindClosestPointOnSpline::AlphaIsSegmentUniform", "[PCG][FindClosestPointOnSpline]")
{
	AddPointInput(MakePointData({ FVector(2000.0, 50.0, 0.0) }));
	AddSplineInput(MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0), FVector(3000.0, 0.0, 0.0) }));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);

	const TArray<float> InputKeys = ReadAttribute<float>(OutData, TEXT("InputKey"));
	const TArray<float> Alphas = ReadAttribute<float>(OutData, TEXT("Alpha"));
	REQUIRE(InputKeys.Num() == 1);
	REQUIRE(Alphas.Num() == 1);

	CHECK(FMath::IsNearlyEqual(InputKeys[0], 1.5f, /*Tolerance=*/0.02f));
	CHECK(FMath::IsNearlyEqual(Alphas[0], 0.75f, /*Tolerance=*/0.02f));
	CHECK(!FMath::IsNearlyEqual(Alphas[0], 2.0f / 3.0f, /*Tolerance=*/0.02f));
}

/**
 * The output is a duplicate of the input: the points keep their original transforms and any
 * pre-existing attribute, in addition to the three new attributes.
 */
TEST_CASE_METHOD(FPCGFindClosestPointOnSplineTest, "PCG::FindClosestPointOnSpline::PreservesInputPointsAndAttrs", "[PCG][FindClosestPointOnSpline]")
{
	const TArray<FVector> InLocations = { FVector(100.0, 20.0, 5.0), FVector(600.0, -10.0, 7.0) };
	UPCGBasePointData* PointData = MakePointData(InLocations);
	AddPointDoubleAttribute(PointData, TEXT("Foo"), { 11.0, 22.0 });
	AddPointInput(PointData);
	AddSplineInput(MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) }));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() == 2);

	// Points are not moved.
	const TConstPCGValueRange<FTransform> OutTransforms = OutData->GetConstTransformValueRange();
	CHECK(OutTransforms[0].GetLocation().Equals(InLocations[0]));
	CHECK(OutTransforms[1].GetLocation().Equals(InLocations[1]));

	// Pre-existing attribute survived...
	const TArray<double> Foo = ReadAttribute<double>(OutData, TEXT("Foo"));
	REQUIRE(Foo.Num() == 2);
	CHECK(FMath::IsNearlyEqual(Foo[0], 11.0));
	CHECK(FMath::IsNearlyEqual(Foo[1], 22.0));

	// ...and the new attributes were added.
	CHECK(HasAttribute(OutData, TEXT("InputKey")));
	CHECK(HasAttribute(OutData, TEXT("Alpha")));
	CHECK(HasAttribute(OutData, TEXT("Location")));
}

/** The three output attribute names are configurable. */
TEST_CASE_METHOD(FPCGFindClosestPointOnSplineTest, "PCG::FindClosestPointOnSpline::CustomAttributeNames", "[PCG][FindClosestPointOnSpline]")
{
	TypedSettings->InputKeyAttributeName = TEXT("MyKey");
	TypedSettings->AlphaAttributeName = TEXT("MyAlpha");
	TypedSettings->LocationAttributeName = TEXT("MyLocation");

	AddPointInput(MakePointData({ FVector(500.0, 50.0, 0.0) }));
	AddSplineInput(MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) }));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);

	CHECK(HasAttribute(OutData, TEXT("MyKey")));
	CHECK(HasAttribute(OutData, TEXT("MyAlpha")));
	CHECK(HasAttribute(OutData, TEXT("MyLocation")));

	// The defaults must not be present.
	CHECK(!HasAttribute(OutData, TEXT("InputKey")));
	CHECK(!HasAttribute(OutData, TEXT("Alpha")));
	CHECK(!HasAttribute(OutData, TEXT("Location")));
}

/** A single spline is broadcast to every point data: 2 point data + 1 spline -> 2 annotated outputs. */
TEST_CASE_METHOD(FPCGFindClosestPointOnSplineTest, "PCG::FindClosestPointOnSpline::SingleSplineBroadcast", "[PCG][FindClosestPointOnSpline]")
{
	AddPointInput(MakePointData({ FVector(250.0, 50.0, 0.0) }));
	AddPointInput(MakePointData({ FVector(500.0, 50.0, 0.0), FVector(750.0, 50.0, 0.0) }));
	AddSplineInput(MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) }));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const TArray<FPCGTaggedData> Outputs = GetOutputs();
	REQUIRE(Outputs.Num() == 2);

	const UPCGBasePointData* Out0 = Cast<UPCGBasePointData>(Outputs[0].Data);
	const UPCGBasePointData* Out1 = Cast<UPCGBasePointData>(Outputs[1].Data);
	REQUIRE(Out0 != nullptr);
	REQUIRE(Out1 != nullptr);
	CHECK(Out0->GetNumPoints() == 1);
	CHECK(Out1->GetNumPoints() == 2);
	CHECK(HasAttribute(Out0, TEXT("Alpha")));
	CHECK(HasAttribute(Out1, TEXT("Alpha")));
}

/** N point data vs M spline data with M != 1 and M != N is an invalid cardinality and logs an error. */
TEST_CASE_METHOD(FPCGFindClosestPointOnSplineTest, "PCG::FindClosestPointOnSpline::MismatchedCardinality_Errors", "[PCG][FindClosestPointOnSpline]")
{
	// 2 point data...
	AddPointInput(MakePointData({ FVector(250.0, 50.0, 0.0) }));
	AddPointInput(MakePointData({ FVector(500.0, 50.0, 0.0) }));
	// ...vs 3 splines.
	AddSplineInput(MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) }));
	AddSplineInput(MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) }));
	AddSplineInput(MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) }));

	FSuppressErrorsScope SuppressErrors(*this);
	ExecuteElement();

	CHECK(NumErrors >= 1);
}

/** A connected-but-empty spline pin (no spline data) forwards the input points unchanged. */
TEST_CASE_METHOD(FPCGFindClosestPointOnSplineTest, "PCG::FindClosestPointOnSpline::NoSpline_ForwardsInput", "[PCG][FindClosestPointOnSpline]")
{
	AddPointInput(MakePointData({ FVector(250.0, 50.0, 0.0), FVector(750.0, 50.0, 0.0) }));
	// No spline input added.

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	CHECK(OutData->GetNumPoints() == 2);
	// Nothing was computed, so the closest-point attributes are absent.
	CHECK(!HasAttribute(OutData, TEXT("Alpha")));
}

/**
 * With bCopyAttributesFromSpline, an interpolatable per-control-point attribute is sampled onto each
 * point at the closest input key. Spline x = 0,1000,2000 with Width = 10,20,30:
 *   - point at x=500  -> key 0.5 in segment 0 -> Width = lerp(10,20,0.5) = 15
 *   - point at x=1500 -> key 1.5 in segment 1 -> Width = lerp(20,30,0.5) = 25
 */
TEST_CASE_METHOD(FPCGFindClosestPointOnSplineTest, "PCG::FindClosestPointOnSpline::CopyAttributesFromSpline", "[PCG][FindClosestPointOnSpline]")
{
	TypedSettings->bCopyAttributesFromSpline = true;

	UPCGSplineData* SplineData = MakeLinearSpline({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0), FVector(2000.0, 0.0, 0.0) });
	SetSplineControlPointAttribute(SplineData, TEXT("Width"), { 10.0, 20.0, 30.0 });

	AddPointInput(MakePointData({ FVector(500.0, 50.0, 0.0), FVector(1500.0, 50.0, 0.0) }));
	AddSplineInput(SplineData);

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() == 2);

	const TArray<double> Width = ReadAttribute<double>(OutData, TEXT("Width"));
	REQUIRE(Width.Num() == 2);
	CHECK(FMath::IsNearlyEqual(Width[0], 15.0, /*Tolerance=*/0.2));
	CHECK(FMath::IsNearlyEqual(Width[1], 25.0, /*Tolerance=*/0.2));
}
