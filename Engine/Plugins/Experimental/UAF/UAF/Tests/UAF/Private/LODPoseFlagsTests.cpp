// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "LODPose.h"
#include "ReferencePose.h"

#include <catch2/catch_test_macros.hpp>

// Turning a flag off must clear that flag and keep the others. The setters used "Flags & Flag" for this, which kept
// the flag and cleared every other one, so a pose that was additive stayed additive after a non-additive SetRefPose.
// The poses here have no transforms, so only the flag update runs.

namespace UE::UAF::Tests
{

namespace Private
{

constexpr ELODPoseFlags AdditiveFlags = ELODPoseFlags::Additive | ELODPoseFlags::MeshSpaceAdditive | ELODPoseFlags::LocalSpaceAdditive;
constexpr ELODPoseFlags OtherFlags = ELODPoseFlags::DisableRetargeting | ELODPoseFlags::UseRawData | ELODPoseFlags::UseSourceData;

} // namespace Private

TEST_CASE("FLODPose.SetRefPoseNonAdditiveClearsAdditiveFlags", "[UAF][unit][MustPass]")
{
	FLODPose Pose;
	Pose.Flags = Private::AdditiveFlags | Private::OtherFlags;

	Pose.SetRefPose(false);

	CHECK(Pose.Flags == Private::OtherFlags);
}

TEST_CASE("FLODPose.SetRefPoseAdditiveAddsAdditiveFlag", "[UAF][unit][MustPass]")
{
	FLODPose Pose;
	Pose.Flags = Private::OtherFlags;

	Pose.SetRefPose(true);

	CHECK(Pose.Flags == (Private::OtherFlags | ELODPoseFlags::Additive));
}

TEST_CASE("TLODPose.PrepareForLODNonAdditiveClearsAdditiveFlags", "[UAF][unit][MustPass]")
{
	FReferencePose ReferencePose;
	FLODPoseHeap Pose;
	Pose.Flags = Private::AdditiveFlags | Private::OtherFlags;

	Pose.PrepareForLOD(ReferencePose, 0, false, false);

	CHECK(Pose.Flags == Private::OtherFlags);
}

TEST_CASE("TLODPose.PrepareForLODAdditiveAddsAdditiveFlag", "[UAF][unit][MustPass]")
{
	FReferencePose ReferencePose;
	FLODPoseHeap Pose;
	Pose.Flags = Private::OtherFlags;

	Pose.PrepareForLOD(ReferencePose, 0, false, true);

	CHECK(Pose.Flags == (Private::OtherFlags | ELODPoseFlags::Additive));
}

TEST_CASE("TLODPose.NonAdditivePrepareOfAdditivePoseIsNotRepeated", "[UAF][unit][MustPass]")
{
	// When the Additive flag stayed set, every non-additive caller found the pose out of date and prepared it again
	FReferencePose ReferencePose;
	FLODPoseHeap Pose;
	Pose.PrepareForLOD(ReferencePose, 0, false, true);
	REQUIRE(Pose.ShouldPrepareForLOD(ReferencePose, 0, false));

	Pose.PrepareForLOD(ReferencePose, 0, false, false);

	CHECK_FALSE(Pose.ShouldPrepareForLOD(ReferencePose, 0, false));
}

TEST_CASE("FLODPose.ClearingAFlagKeepsTheOthers", "[UAF][unit][MustPass]")
{
	const ELODPoseFlags AllFlags = Private::AdditiveFlags | Private::OtherFlags;

	FLODPose Pose;

	Pose.Flags = AllFlags;
	Pose.SetDisableRetargeting(false);
	CHECK(Pose.Flags == (AllFlags & ~ELODPoseFlags::DisableRetargeting));

	Pose.Flags = AllFlags;
	Pose.SetUseRAWData(false);
	CHECK(Pose.Flags == (AllFlags & ~ELODPoseFlags::UseRawData));

	Pose.Flags = AllFlags;
	Pose.SetUseSourceData(false);
	CHECK(Pose.Flags == (AllFlags & ~ELODPoseFlags::UseSourceData));
}

TEST_CASE("FLODPose.SettingAFlagKeepsTheOthers", "[UAF][unit][MustPass]")
{
	FLODPose Pose;

	Pose.Flags = Private::AdditiveFlags;
	Pose.SetDisableRetargeting(true);
	CHECK(Pose.Flags == (Private::AdditiveFlags | ELODPoseFlags::DisableRetargeting));

	Pose.Flags = Private::AdditiveFlags;
	Pose.SetUseRAWData(true);
	CHECK(Pose.Flags == (Private::AdditiveFlags | ELODPoseFlags::UseRawData));

	Pose.Flags = Private::AdditiveFlags;
	Pose.SetUseSourceData(true);
	CHECK(Pose.Flags == (Private::AdditiveFlags | ELODPoseFlags::UseSourceData));
}

} // namespace UE::UAF::Tests
