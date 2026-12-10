// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AnimNextControlRigHierarchyMappings.h"
#include "AnimNextControlRigPoseAdapter.h"
#include "BoneIndices.h"
#include "ControlRig.h"
#include "Rigs/RigHierarchy.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::ControlRig::Tests
{
	// The index caches are protected. Derive to seed a mapped state without a skeleton or a
	// FBoneContainer, and to read back the array lengths that PreUnlinked must keep in agreement.
	struct FPoseAdapterProbe : public FAnimNextControlRigPoseAdapter
	{
		// Reproduces the state UpdateInputOutputMappingIfRequired leaves behind: all four
		// per-bone arrays sized to the same bone count. Storage indices stay INDEX_NONE so
		// no hierarchy element is required.
		void SeedMappedState(int32 InNumBones)
		{
			LocalPoseIndices.Init(INDEX_NONE, InNumBones);
			GlobalPoseIndices.Init(INDEX_NONE, InNumBones);

			ParentPoseIndices.Reset(InNumBones);
			RequiresHierarchyForSpaceConversion.Reset(InNumBones);
			for (int32 Index = 0; Index < InNumBones; Index++)
			{
				// Compact pose guarantees parent index < own index; bone 0 has no parent.
				ParentPoseIndices.Add(FCompactPoseBoneIndex(Index - 1));
				RequiresHierarchyForSpaceConversion.Add(false);
			}
		}

		int32 NumLocalPoseIndices() const { return LocalPoseIndices.Num(); }
		int32 NumGlobalPoseIndices() const { return GlobalPoseIndices.Num(); }
		int32 NumParentPoseIndices() const { return ParentPoseIndices.Num(); }
		int32 NumSpaceConversionFlags() const { return RequiresHierarchyForSpaceConversion.Num(); }

		// IsLinkedTo is protected on FRigHierarchyPoseAdapter.
		bool IsLinkedToHierarchy(const URigHierarchy* InHierarchy) const { return IsLinkedTo(InHierarchy); }
	};

	// PoseAdapter is protected on the mappings struct. Derive to install a seeded adapter.
	struct FHierarchyMappingsProbe : public FAnimNextControlRigHierarchyMappings
	{
		TSharedPtr<FPoseAdapterProbe> InstallSeededPoseAdapter(int32 InNumBones)
		{
			TSharedPtr<FPoseAdapterProbe> Probe = MakeShared<FPoseAdapterProbe>();
			Probe->SeedMappedState(InNumBones);
			PoseAdapter = Probe;
			return Probe;
		}
	};

	// UControlRig owns the hierarchy the adapter links to. A bare instance is enough here:
	// these tests exercise the adapter/mappings state machine, not rig evaluation.
	UControlRig* CreateControlRig(UObject* Outer)
	{
		UControlRig* ControlRig = NewObject<UControlRig>(Outer, UControlRig::StaticClass(), NAME_None, RF_Transient);
		if (ControlRig != nullptr)
		{
			ControlRig->PostInitInstanceIfRequired();
		}
		return ControlRig;
	}
}

/**
 * UE-393039: recompiling a Control Rig that is ticking elsewhere asserts in
 * FControlRigPoseAdapter::ConvertToLocalPose.
 *
 * The recompile requests construction, construction calls URigHierarchy::ResetToDefault, and that
 * unlinks the pose adapter from inside Evaluate_AnyThread. PreUnlinked cleared LocalPoseIndices and
 * GlobalPoseIndices but not ParentPoseIndices or RequiresHierarchyForSpaceConversion, so the
 * per-bone arrays disagreed and the next ConvertToLocalPose asserted.
 */
TEST_CASE("FControlRigPoseAdapter.PreUnlinkedKeepsPerBoneArrayLengthsInAgreement", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig::Tests;

	TStrongObjectPtr<UPackage> HostObject(CreatePackage(TEXT("/Temp/UAFControlRigPoseAdapterTests_PreUnlinked")));
	REQUIRE_MESSAGE("Failed to create host package", HostObject.IsValid());

	UControlRig* ControlRig = CreateControlRig(HostObject.Get());
	REQUIRE_MESSAGE("Failed to create control rig", ControlRig != nullptr);

	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	REQUIRE_MESSAGE("Control rig should own a hierarchy", Hierarchy != nullptr);

	constexpr int32 NumBones = 3;
	TSharedPtr<FPoseAdapterProbe> PoseAdapter = MakeShared<FPoseAdapterProbe>();
	PoseAdapter->SeedMappedState(NumBones);

	Hierarchy->LinkPoseAdapter(PoseAdapter);
	REQUIRE_MESSAGE("Pose adapter should be linked", PoseAdapter->IsLinkedToHierarchy(Hierarchy));

	// What ResetToDefault does to the adapter during construction.
	Hierarchy->UnlinkPoseAdapter();

	CHECK_EQUAL(PoseAdapter->NumLocalPoseIndices(), 0);
	CHECK_EQUAL(PoseAdapter->NumGlobalPoseIndices(), 0);
	REQUIRE_EQUAL(PoseAdapter->NumParentPoseIndices(), PoseAdapter->NumGlobalPoseIndices());
	REQUIRE_EQUAL(PoseAdapter->NumSpaceConversionFlags(), PoseAdapter->NumGlobalPoseIndices());

	// The reported crash site. The REQUIREs above stop the test before this line if the
	// invariant is broken, so a regression reports a failure rather than aborting the run.
	PoseAdapter->ConvertToLocalPose(Hierarchy);
	PoseAdapter->ConvertToGlobalPose(Hierarchy);
}

/**
 * The post-evaluate recovery in FUAFControlRigAnimOp::EvaluateValues rebuilds the mapping only when
 * IsUpdateToDate reports false. Pin that report for an adapter that was unlinked out of band.
 */
TEST_CASE("FAnimNextControlRigHierarchyMappings.IsUpdateToDateFalseAfterOutOfBandUnlink", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig::Tests;

	TStrongObjectPtr<UPackage> HostObject(CreatePackage(TEXT("/Temp/UAFControlRigPoseAdapterTests_UpdateToDate")));
	REQUIRE_MESSAGE("Failed to create host package", HostObject.IsValid());

	UControlRig* ControlRig = CreateControlRig(HostObject.Get());
	REQUIRE_MESSAGE("Failed to create control rig", ControlRig != nullptr);

	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	REQUIRE_MESSAGE("Control rig should own a hierarchy", Hierarchy != nullptr);

	constexpr int32 NumBones = 3;
	FHierarchyMappingsProbe Mappings;
	TSharedPtr<FPoseAdapterProbe> PoseAdapter = Mappings.InstallSeededPoseAdapter(NumBones);

	Mappings.LinkToHierarchy(Hierarchy);
	REQUIRE_MESSAGE("A linked adapter with a committed mapping should report up to date", Mappings.IsUpdateToDate(Hierarchy));

	Hierarchy->UnlinkPoseAdapter();

	CHECK_FALSE_MESSAGE("An unlinked adapter must report out of date so the caller rebuilds the mapping", Mappings.IsUpdateToDate(Hierarchy));
}

/**
 * IsUpdateToDate runs once more per frame now that EvaluateValues re-checks after evaluation.
 * It must tolerate a mappings struct whose InitializeInstance never ran.
 */
TEST_CASE("FAnimNextControlRigHierarchyMappings.IsUpdateToDateHandlesMissingPoseAdapter", "[UAF][UAFControlRig][unit][MustPass]")
{
	using namespace UE::UAF::ControlRig::Tests;

	TStrongObjectPtr<UPackage> HostObject(CreatePackage(TEXT("/Temp/UAFControlRigPoseAdapterTests_NoAdapter")));
	REQUIRE_MESSAGE("Failed to create host package", HostObject.IsValid());

	UControlRig* ControlRig = CreateControlRig(HostObject.Get());
	REQUIRE_MESSAGE("Failed to create control rig", ControlRig != nullptr);

	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	REQUIRE_MESSAGE("Control rig should own a hierarchy", Hierarchy != nullptr);

	UE::UAF::ControlRig::FAnimNextControlRigHierarchyMappings Mappings;
	CHECK_FALSE_MESSAGE("Mappings without a pose adapter must report out of date", Mappings.IsUpdateToDate(Hierarchy));
}
