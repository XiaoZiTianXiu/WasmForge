// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AssetRegistry/AssetData.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "Rigs/FKControlRig.h"
#include "UAFControlRigKind.h"
#include "UObject/TopLevelAssetPath.h"
#include "Units/Execution/RigUnit_InverseExecution.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::ControlRig::Tests
{
	// A Control Rig asset that exists only as registry data, so the unloaded path can be exercised
	// without an asset on disk
	static FAssetData MakeRigAssetData(FAssetDataTagMap Tags)
	{
		return FAssetData(
			FName(TEXT("/Game/Test/UAFControlRigKindFixture")),
			FName(TEXT("/Game/Test")),
			FName(TEXT("UAFControlRigKindFixture")),
			FTopLevelAssetPath(FName(TEXT("/Script/ControlRig")), FName(TEXT("ControlRigRuntimeAsset"))),
			MoveTemp(Tags));
	}

	static FAssetData MakeRigAssetDataWithTag(const TCHAR* TagName, const TCHAR* TagValue)
	{
		FAssetDataTagMap Tags;
		Tags.Add(FName(TagName), TagValue);
		return MakeRigAssetData(MoveTemp(Tags));
	}

	// The current name of the Backwards Solve event, read from the unit so a rename cannot leave these
	// tests asserting against a name that no longer exists
	static FString BackwardsSolveEventName()
	{
		return FRigUnit_InverseExecution::EventName.ToString();
	}
}

TEST_CASE("UAFControlRigKind.AssetData_FallsBackToTheBoolTag", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig;
	using namespace UE::UAF::ControlRig::Tests;

	const TOptional<EUAFControlRigKind> Modifier = GetControlRigKind(MakeRigAssetDataWithTag(TEXT("bSupportsInversion"), TEXT("True")));
	REQUIRE(Modifier.IsSet());
	CHECK_EQUAL(Modifier.GetValue(), EUAFControlRigKind::Modifier);

	const TOptional<EUAFControlRigKind> Generator = GetControlRigKind(MakeRigAssetDataWithTag(TEXT("bSupportsInversion"), TEXT("False")));
	REQUIRE(Generator.IsSet());
	CHECK_EQUAL(Generator.GetValue(), EUAFControlRigKind::Generator);
}

TEST_CASE("UAFControlRigKind.AssetData_EventListDecides", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig;
	using namespace UE::UAF::ControlRig::Tests;

	// Every RigVM asset saved in years carries its event list, which is the record that the bool tag is computed from
	const FString EventList = FString::Printf(TEXT("Construction Event,Forward Solve,%s"), *BackwardsSolveEventName());

	const TOptional<EUAFControlRigKind> Modifier = GetControlRigKind(MakeRigAssetDataWithTag(TEXT("SupportedEventNames"), *EventList));
	REQUIRE(Modifier.IsSet());
	CHECK_EQUAL(Modifier.GetValue(), EUAFControlRigKind::Modifier);

	const TOptional<EUAFControlRigKind> Generator = GetControlRigKind(MakeRigAssetDataWithTag(TEXT("SupportedEventNames"), TEXT("Construction Event,Forward Solve")));
	REQUIRE(Generator.IsSet());
	CHECK_EQUAL(Generator.GetValue(), EUAFControlRigKind::Generator);
}

TEST_CASE("UAFControlRigKind.AssetData_MatchesTheLegacyEventName", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig;
	using namespace UE::UAF::ControlRig::Tests;

	// A rig saved before the rename carries "Inverse". The remap that produces the current name runs on
	// load, so it never reaches registry data written by the older save
	const TOptional<EUAFControlRigKind> Kind = GetControlRigKind(MakeRigAssetDataWithTag(TEXT("SupportedEventNames"), TEXT("Forward Solve,Inverse")));
	REQUIRE(Kind.IsSet());
	CHECK_EQUAL(Kind.GetValue(), EUAFControlRigKind::Modifier);
}

TEST_CASE("UAFControlRigKind.AssetData_PrefersTheEventListOverTheBoolTag", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig;
	using namespace UE::UAF::ControlRig::Tests;

	// bSupportsInversion holds its default false on every rig saved before it was computed from the events, and the
	// registry still tags that false. This is the state of CR_Mannequin_Body and of the Control Rig modules
	FAssetDataTagMap Tags;
	Tags.Add(FName(TEXT("bSupportsInversion")), TEXT("False"));
	Tags.Add(FName(TEXT("SupportedEventNames")), *FString::Printf(TEXT("Forward Solve,%s"), *BackwardsSolveEventName()));

	const TOptional<EUAFControlRigKind> Kind = GetControlRigKind(MakeRigAssetData(MoveTemp(Tags)));
	REQUIRE(Kind.IsSet());
	CHECK_EQUAL(Kind.GetValue(), EUAFControlRigKind::Modifier);
}

TEST_CASE("UAFControlRigKind.AssetData_ReportsNothingWithoutEitherTag", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig;
	using namespace UE::UAF::ControlRig::Tests;

	// An unknown rig has to stay distinguishable from a Generator. A picker may hide it, and a compile
	// may reject it, and those callers need to make that choice for themselves
	CHECK_FALSE(GetControlRigKind(MakeRigAssetData(FAssetDataTagMap())).IsSet());

	// An unrelated tag is no more informative than no tags at all
	CHECK_FALSE(GetControlRigKind(MakeRigAssetDataWithTag(TEXT("bSupportsControls"), TEXT("True"))).IsSet());
}

TEST_CASE("UAFControlRigKind.AssetData_MatchesAnEventNameAsASubstring", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig;
	using namespace UE::UAF::ControlRig::Tests;

	// Each entry is tested as a substring, because the exported list can carry decoration around a name.
	// This over-matches an event whose name merely contains the legacy one. The Sequencer bake filter
	// accepts the same trade, and a stricter test would reject the decorated entries it exists to read
	const TOptional<EUAFControlRigKind> Kind = GetControlRigKind(MakeRigAssetDataWithTag(TEXT("SupportedEventNames"), TEXT("Forward Solve,MyInverseKinematics")));
	REQUIRE(Kind.IsSet());
	CHECK_EQUAL(Kind.GetValue(), EUAFControlRigKind::Modifier);
}

TEST_CASE("UAFControlRigKind.AssetData_RecognizesARigModule", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig;
	using namespace UE::UAF::ControlRig::Tests;

	// A rig module runs only inside a modular rig, so the pickers must leave it out. The package stores the enum by
	// its full name, so accept that and the short name
	CHECK(IsRigModule(MakeRigAssetDataWithTag(TEXT("ControlRigType"), TEXT("EControlRigType::RigModule"))));
	CHECK(IsRigModule(MakeRigAssetDataWithTag(TEXT("ControlRigType"), TEXT("RigModule"))));
	CHECK_FALSE(IsRigModule(MakeRigAssetDataWithTag(TEXT("ControlRigType"), TEXT("IndependentRig"))));
	CHECK_FALSE(IsRigModule(MakeRigAssetDataWithTag(TEXT("ControlRigType"), TEXT("ModularRig"))));

	// A rig saved before the type existed is an independent rig
	CHECK_FALSE(IsRigModule(MakeRigAssetData(FAssetDataTagMap())));
}

TEST_CASE("UAFControlRigKind.ScopedEnforcementRestoresTheMode", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig;

	// Tests set the mode through this scope, so it must nest and must leave the mode as it found it
	const bool bWasEnforced = IsRigKindEnforced();
	{
		const FScopedRigKindEnforcement NotEnforced(false);
		CHECK_FALSE(IsRigKindEnforced());
		{
			const FScopedRigKindEnforcement Enforced(true);
			CHECK(IsRigKindEnforced());
		}
		CHECK_FALSE(IsRigKindEnforced());
	}
	CHECK_EQUAL(IsRigKindEnforced(), bWasEnforced);
}

TEST_CASE("UAFControlRigKind.Loaded_InvalidReferenceIsAGenerator", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig;

	// A node with no rig assigned produces a full pose, so it belongs with the generators
	const FControlRigAssetStrongReference Reference;
	REQUIRE_FALSE(Reference.IsValid());
	CHECK_EQUAL(GetControlRigKind(Reference), EUAFControlRigKind::Generator);
}

TEST_CASE("UAFControlRigKind.Loaded_FKRigIsAModifier", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig;

	// A FK rig maps the incoming pose onto its controls without declaring a Backwards Solve event, so
	// the event test alone would misfile it
	FControlRigAssetStrongReference Reference;
	Reference.Set(TSubclassOf<UControlRig>(UFKControlRig::StaticClass()));

	REQUIRE(Reference.IsValid());
	REQUIRE(Reference.GetSupportedEvents().IsEmpty());
	CHECK_EQUAL(GetControlRigKind(Reference), EUAFControlRigKind::Modifier);
}

TEST_CASE("UAFControlRigKind.Loaded_ARigWithNoBackwardsSolveIsAGenerator", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig;

	// A bare UControlRig class has no VM, so it reports no events at all
	FControlRigAssetStrongReference Reference;
	Reference.Set(TSubclassOf<UControlRig>(UControlRig::StaticClass()));

	REQUIRE(Reference.IsValid());
	CHECK_EQUAL(GetControlRigKind(Reference), EUAFControlRigKind::Generator);
}
