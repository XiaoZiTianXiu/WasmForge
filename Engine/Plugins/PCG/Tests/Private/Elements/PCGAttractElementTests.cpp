// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// =============================================================================
// PCG Attract Element Tests
//
// Tests for UPCGAttractSettings
// (Engine/Plugins/PCG/Source/PCG/Private/Elements/PCGAttractElement.cpp), focused on the
// "copy all attributes" capability and the "Find Closest Point" preconfigured alias that replaced the
// former standalone PCGFindClosestPoint node.
//
// The element takes two Point pins (Source + Target). For each source point it finds a target (here:
// the closest within Distance) and interpolates the mapped attributes toward it by Weight. The
// "Find Closest Point" alias (preconfigured index 0) clears the default Position->Position mapping so
// the points do NOT move, enables copy-all, and writes the matched target index into a
// "TargetPointIndex" int32 attribute (-1 when no target is within Distance).
//
// Tests use points along +X so the closest-point geometry is hand-computable. The test harness runs
// single-threaded (NumAvailableTasks == 1), so results are deterministic. Unlike the former node, the
// Attract search radius is the much smaller Distance (default 100), so tests set it explicitly.
//
// Test summary:
//
// Find Closest Point alias (parity with the removed node):
//  - Alias_Configures:            ApplyPreconfiguredSettings(0) clears the mapping, enables copy-all + index output.
//  - Alias_ClosestIndexAndPreservesPoints: each source gets the nearest target index; points are not moved.
//  - Alias_OutOfRange_IndexNone:  a source with no target within Distance gets index -1.
//  - Alias_SelfExclusion:         same data on both pins -> a point matches the closest *other* point.
//  - Alias_CopyAttributesFromTarget: the closest target's attribute is copied onto the source point.
//  - Alias_NToOneBroadcast:       a single target data is broadcast across N source data.
//
// Copy-all attribute semantics:
//  - CopyAll_FastPathVerbatim:    Weight == 1 copies every target attribute verbatim (no blending).
//  - CopyAll_InterpolatesShared:  Weight == 0.5 blends attributes shared with the source; target-only stay verbatim.
//
// Cardinality:
//  - MismatchedCardinality_Errors: N source vs M(!=1,!=N) target logs an error.
// =============================================================================

#include "PCGTestsCommon.h"

#include "PCGCommon.h"
#include "PCGContext.h"
#include "Data/PCGBasePointData.h"
#include "Elements/PCGAttractElement.h"
#include "Metadata/PCGAttributePropertySelector.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttribute.h"
#include "Metadata/Accessors/PCGAttributeAccessorHelpers.h"
#include "Utils/PCGPreconfiguration.h"

#include <catch2/catch_test_macros.hpp>

#include "TestHarness.h"

class FPCGAttractTest : public PCGTests::FPCGSingleElementBaseTest<UPCGAttractSettings>
{
public:
	// Attract's input pin labels (private to the .cpp, asserted here as part of the contract).
	static const FName SourceLabel() { return TEXT("Source"); }
	static const FName TargetLabel() { return TEXT("Target"); }

	// The attribute the "Find Closest Point" alias writes (private to the .cpp, asserted here as the alias contract).
	inline static const FName TargetPointIndexName = TEXT("TargetPointIndex");

	// A large radius so the closest-point geometry below is purely about proximity, not the search distance.
	static constexpr double LargeDistance = 1.0e6;

	/** Point data with one point per location. Small uniform bounds keep the octree matching on proximity. */
	UPCGBasePointData* MakePointData(const TArray<FVector>& Locations)
	{
		UPCGBasePointData* PointData = CreatePointData();
		PointData->SetNumPoints(Locations.Num());
		PointData->AllocateProperties(EPCGPointNativeProperties::Transform);
		PointData->SetBoundsMin(FVector(-1.0));
		PointData->SetBoundsMax(FVector(1.0));

		TPCGValueRange<FTransform> Transforms = PointData->GetTransformValueRange();
		for (int32 i = 0; i < Locations.Num(); ++i)
		{
			Transforms[i] = FTransform(Locations[i]);
		}
		return PointData;
	}

	/** Add a deterministic per-point double attribute. */
	void AddPointDoubleAttribute(UPCGBasePointData* PointData, FName AttributeName, const TArray<double>& Values)
	{
		PointData->AllocateProperties(EPCGPointNativeProperties::MetadataEntry);
		UPCGMetadata* Metadata = PointData->MutableMetadata();
		FPCGMetadataAttribute<double>* Attribute = Metadata->CreateAttribute<double>(AttributeName, /*DefaultValue=*/0.0, /*bAllowsInterpolation=*/true, /*bOverrideParent=*/false);
		REQUIRE(Attribute);

		TPCGValueRange<PCGMetadataEntryKey> Entries = PointData->GetMetadataEntryValueRange();
		for (int32 i = 0; i < Values.Num(); ++i)
		{
			Metadata->InitializeOnSet(Entries[i]);
			Attribute->SetValue(Entries[i], Values[i]);
		}
	}

	/** Configure the node exactly as the "Find Closest Point" preconfigured alias does (index 0). */
	void ConfigureAsFindClosestPointAlias()
	{
		// PreconfiguredIndex 0 == PCGAttractElement::Constants::FindClosestPointAliasIndex (private to the .cpp).
		TypedSettings->ApplyPreconfiguredSettings(FPCGPreConfiguredSettingsInfo(0));
	}

	void AddSourceInput(UPCGBasePointData* PointData)
	{
		FPCGTaggedData& Tagged = InputData.TaggedData.Emplace_GetRef();
		Tagged.Data = PointData;
		Tagged.Pin = SourceLabel();
	}

	void AddTargetInput(UPCGBasePointData* PointData)
	{
		FPCGTaggedData& Tagged = InputData.TaggedData.Emplace_GetRef();
		Tagged.Data = PointData;
		Tagged.Pin = TargetLabel();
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
 * The "Find Closest Point" alias sets the node up to find the nearest target, copy all its attributes and
 * record the matched index, without moving the source points (no position mapping).
 */
TEST_CASE_METHOD(FPCGAttractTest, "PCG::Attract::Alias_Configures", "[PCG][Attract]")
{
	ConfigureAsFindClosestPointAlias();

	CHECK(TypedSettings->Mode == EPCGAttractMode::Closest);
	CHECK(TypedSettings->SourceAndTargetAttributeMapping.IsEmpty());
	CHECK(TypedSettings->bCopyAllAttributesFromTarget);
	CHECK(TypedSettings->bOutputAttractIndex);
	CHECK(TypedSettings->OutputAttractIndexAttribute.GetAttributeName() == TargetPointIndexName);

#if WITH_EDITOR
	// The alias is exposed as its own palette entry.
	const TArray<FPCGPreConfiguredSettingsInfo> Preconfigured = TypedSettings->GetPreconfiguredInfo();
	REQUIRE(Preconfigured.Num() == 1);
	CHECK(Preconfigured[0].PreconfiguredIndex == 0);
#endif // WITH_EDITOR
}

/**
 * Targets at x = 0 / 100 / 1000; sources at x = 10 / 60 / 5000 are closest to targets 0 / 1 / 2.
 * The alias does not move points, so the output mirrors the source locations.
 */
TEST_CASE_METHOD(FPCGAttractTest, "PCG::Attract::Alias_ClosestIndexAndPreservesPoints", "[PCG][Attract]")
{
	ConfigureAsFindClosestPointAlias();
	TypedSettings->Distance = LargeDistance;

	AddSourceInput(MakePointData({ FVector(10.0, 0.0, 0.0), FVector(60.0, 0.0, 0.0), FVector(5000.0, 0.0, 0.0) }));
	AddTargetInput(MakePointData({ FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) }));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() == 3);

	// Points are not moved by the alias.
	const TConstPCGValueRange<FTransform> OutTransforms = OutData->GetConstTransformValueRange();
	CHECK(OutTransforms[0].GetLocation().Equals(FVector(10.0, 0.0, 0.0)));
	CHECK(OutTransforms[1].GetLocation().Equals(FVector(60.0, 0.0, 0.0)));
	CHECK(OutTransforms[2].GetLocation().Equals(FVector(5000.0, 0.0, 0.0)));

	const TArray<int32> Indices = ReadAttribute<int32>(OutData, TargetPointIndexName);
	REQUIRE(Indices.Num() == 3);
	CHECK(Indices[0] == 0);
	CHECK(Indices[1] == 1);
	CHECK(Indices[2] == 2);
}

/**
 * With a 50cm radius, source 0 (10cm to target 0) and source 1 (40cm to target 1) still match, but source 2
 * has no target within range and must get INDEX_NONE.
 */
TEST_CASE_METHOD(FPCGAttractTest, "PCG::Attract::Alias_OutOfRange_IndexNone", "[PCG][Attract]")
{
	ConfigureAsFindClosestPointAlias();
	TypedSettings->Distance = 50.0;

	AddSourceInput(MakePointData({ FVector(10.0, 0.0, 0.0), FVector(60.0, 0.0, 0.0), FVector(5000.0, 0.0, 0.0) }));
	AddTargetInput(MakePointData({ FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) }));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);

	const TArray<int32> Indices = ReadAttribute<int32>(OutData, TargetPointIndexName);
	REQUIRE(Indices.Num() == 3);
	CHECK(Indices[0] == 0);
	CHECK(Indices[1] == 1);
	CHECK(Indices[2] == INDEX_NONE);
}

/**
 * When the same data is wired to both pins, a point must not match itself - it gets the closest *other* point.
 * Points at x = 0 / 100 / 250: closest other is 1 / 0 / 1 respectively.
 */
TEST_CASE_METHOD(FPCGAttractTest, "PCG::Attract::Alias_SelfExclusion", "[PCG][Attract]")
{
	ConfigureAsFindClosestPointAlias();
	TypedSettings->Distance = LargeDistance;

	UPCGBasePointData* PointData = MakePointData({ FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0), FVector(250.0, 0.0, 0.0) });
	AddSourceInput(PointData);
	AddTargetInput(PointData); // Same object on both pins.

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);

	const TArray<int32> Indices = ReadAttribute<int32>(OutData, TargetPointIndexName);
	REQUIRE(Indices.Num() == 3);
	CHECK(Indices[0] == 1);
	CHECK(Indices[1] == 0);
	CHECK(Indices[2] == 1);
}

/**
 * With the alias (copy-all enabled), the closest target's attribute is copied onto each source point.
 * Targets at x = 0 / 100 / 1000 carry Value = 111 / 222 / 333; sources at 10 / 60 / 1100 match targets
 * 0 / 1 / 2 and therefore receive 111 / 222 / 333.
 */
TEST_CASE_METHOD(FPCGAttractTest, "PCG::Attract::Alias_CopyAttributesFromTarget", "[PCG][Attract]")
{
	ConfigureAsFindClosestPointAlias();
	TypedSettings->Distance = LargeDistance;

	UPCGBasePointData* TargetData = MakePointData({ FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) });
	AddPointDoubleAttribute(TargetData, TEXT("Value"), { 111.0, 222.0, 333.0 });

	AddSourceInput(MakePointData({ FVector(10.0, 0.0, 0.0), FVector(60.0, 0.0, 0.0), FVector(1100.0, 0.0, 0.0) }));
	AddTargetInput(TargetData);

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() == 3);

	const TArray<int32> Indices = ReadAttribute<int32>(OutData, TargetPointIndexName);
	REQUIRE(Indices.Num() == 3);
	CHECK(Indices[0] == 0);
	CHECK(Indices[1] == 1);
	CHECK(Indices[2] == 2);

	// The copied value comes from the closest target point (verbatim - the alias keeps Weight at 1).
	const TArray<double> Values = ReadAttribute<double>(OutData, TEXT("Value"));
	REQUIRE(Values.Num() == 3);
	CHECK(FMath::IsNearlyEqual(Values[0], 111.0));
	CHECK(FMath::IsNearlyEqual(Values[1], 222.0));
	CHECK(FMath::IsNearlyEqual(Values[2], 333.0));
}

/**
 * A single target data is broadcast across N source data (N:1): 2 source data + 1 target -> 2 outputs.
 * Source 0 (x=100) -> target index 0; source 1 (x=900) -> target index 1 (targets at x = 0 / 1000).
 */
TEST_CASE_METHOD(FPCGAttractTest, "PCG::Attract::Alias_NToOneBroadcast", "[PCG][Attract]")
{
	ConfigureAsFindClosestPointAlias();
	TypedSettings->Distance = LargeDistance;

	AddSourceInput(MakePointData({ FVector(100.0, 0.0, 0.0) }));
	AddSourceInput(MakePointData({ FVector(900.0, 0.0, 0.0) }));
	AddTargetInput(MakePointData({ FVector(0.0, 0.0, 0.0), FVector(1000.0, 0.0, 0.0) }));

	ExecuteElement();

	CHECK(NumErrors == 0);

	const TArray<FPCGTaggedData> Outputs = GetOutputs();
	REQUIRE(Outputs.Num() == 2);

	const UPCGBasePointData* Out0 = Cast<UPCGBasePointData>(Outputs[0].Data);
	const UPCGBasePointData* Out1 = Cast<UPCGBasePointData>(Outputs[1].Data);
	REQUIRE(Out0 != nullptr);
	REQUIRE(Out1 != nullptr);

	const TArray<int32> Indices0 = ReadAttribute<int32>(Out0, TargetPointIndexName);
	const TArray<int32> Indices1 = ReadAttribute<int32>(Out1, TargetPointIndexName);
	REQUIRE(Indices0.Num() == 1);
	REQUIRE(Indices1.Num() == 1);
	CHECK(Indices0[0] == 0);
	CHECK(Indices1[0] == 1);
}

/**
 * Copy-all with Weight == 1 (no interpolation configured) copies every target attribute verbatim. The
 * position mapping is cleared so the points stay put and only the attribute copy is exercised. A "Shared"
 * attribute exists on both source and target but is still taken from the target (no blending), and a
 * "TargetOnly" attribute that exists only on the target is brought across.
 */
TEST_CASE_METHOD(FPCGAttractTest, "PCG::Attract::CopyAll_FastPathVerbatim", "[PCG][Attract]")
{
	TypedSettings->SourceAndTargetAttributeMapping.Empty(); // Don't move points.
	TypedSettings->bCopyAllAttributesFromTarget = true;
	TypedSettings->Distance = LargeDistance;
	// Weight stays at its default of 1.0 -> no interpolation -> verbatim copy.

	UPCGBasePointData* TargetData = MakePointData({ FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0) });
	AddPointDoubleAttribute(TargetData, TEXT("Shared"), { 10.0, 20.0 });
	AddPointDoubleAttribute(TargetData, TEXT("TargetOnly"), { 111.0, 222.0 });

	UPCGBasePointData* SourceData = MakePointData({ FVector(5.0, 0.0, 0.0), FVector(95.0, 0.0, 0.0) });
	AddPointDoubleAttribute(SourceData, TEXT("Shared"), { 1000.0, 2000.0 });

	AddSourceInput(SourceData);
	AddTargetInput(TargetData);

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() == 2);

	// Shared exists on both ends but, with Weight == 1, comes straight from the target (no blend).
	const TArray<double> Shared = ReadAttribute<double>(OutData, TEXT("Shared"));
	REQUIRE(Shared.Num() == 2);
	CHECK(FMath::IsNearlyEqual(Shared[0], 10.0));
	CHECK(FMath::IsNearlyEqual(Shared[1], 20.0));

	// TargetOnly is brought across from the target.
	const TArray<double> TargetOnly = ReadAttribute<double>(OutData, TEXT("TargetOnly"));
	REQUIRE(TargetOnly.Num() == 2);
	CHECK(FMath::IsNearlyEqual(TargetOnly[0], 111.0));
	CHECK(FMath::IsNearlyEqual(TargetOnly[1], 222.0));
}

/**
 * Copy-all with Weight == 0.5 blends the attributes that exist on both source and target, while target-only
 * attributes are still copied verbatim (there is no source value to blend with). Source "Shared" 1000 / 2000
 * blended with target 10 / 20 at 0.5 gives 505 / 1010; "TargetOnly" 111 / 222 is copied as-is.
 */
TEST_CASE_METHOD(FPCGAttractTest, "PCG::Attract::CopyAll_InterpolatesShared", "[PCG][Attract]")
{
	TypedSettings->SourceAndTargetAttributeMapping.Empty(); // Isolate the copy-all attributes.
	TypedSettings->bCopyAllAttributesFromTarget = true;
	TypedSettings->Weight = 0.5;
	TypedSettings->Distance = LargeDistance;

	UPCGBasePointData* TargetData = MakePointData({ FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0) });
	AddPointDoubleAttribute(TargetData, TEXT("Shared"), { 10.0, 20.0 });
	AddPointDoubleAttribute(TargetData, TEXT("TargetOnly"), { 111.0, 222.0 });

	UPCGBasePointData* SourceData = MakePointData({ FVector(5.0, 0.0, 0.0), FVector(95.0, 0.0, 0.0) });
	AddPointDoubleAttribute(SourceData, TEXT("Shared"), { 1000.0, 2000.0 });

	AddSourceInput(SourceData);
	AddTargetInput(TargetData);

	ExecuteElement();

	CHECK(NumErrors == 0);

	const UPCGBasePointData* OutData = GetSingleOutput();
	REQUIRE(OutData != nullptr);
	REQUIRE(OutData->GetNumPoints() == 2);

	// Shared is on both ends -> blended toward the target by Weight (0.5).
	const TArray<double> Shared = ReadAttribute<double>(OutData, TEXT("Shared"));
	REQUIRE(Shared.Num() == 2);
	CHECK(FMath::IsNearlyEqual(Shared[0], 505.0));
	CHECK(FMath::IsNearlyEqual(Shared[1], 1010.0));

	// TargetOnly has no source counterpart -> copied verbatim.
	const TArray<double> TargetOnly = ReadAttribute<double>(OutData, TEXT("TargetOnly"));
	REQUIRE(TargetOnly.Num() == 2);
	CHECK(FMath::IsNearlyEqual(TargetOnly[0], 111.0));
	CHECK(FMath::IsNearlyEqual(TargetOnly[1], 222.0));
}

/** N source data vs M target data with M != 1 and M != N is an invalid cardinality and logs an error. */
TEST_CASE_METHOD(FPCGAttractTest, "PCG::Attract::MismatchedCardinality_Errors", "[PCG][Attract]")
{
	// 2 source data...
	AddSourceInput(MakePointData({ FVector(100.0, 0.0, 0.0) }));
	AddSourceInput(MakePointData({ FVector(200.0, 0.0, 0.0) }));
	// ...vs 3 target data.
	AddTargetInput(MakePointData({ FVector(0.0, 0.0, 0.0) }));
	AddTargetInput(MakePointData({ FVector(0.0, 0.0, 0.0) }));
	AddTargetInput(MakePointData({ FVector(0.0, 0.0, 0.0) }));

	FSuppressErrorsScope SuppressErrors(*this);
	ExecuteElement();

	CHECK(NumErrors >= 1);
}
