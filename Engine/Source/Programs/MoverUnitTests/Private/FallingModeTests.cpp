// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Time-accounting tests for UFallingMode and UAsyncFallingMode against real collision in the physics-backed object simulation.
// Zero-progress refund tests check that a blocked step uses up its time instead of refunding it forever; hit-time tests compare
// blocked motion against analytically integrated and split-step motion.

#include "MoverTestPhysicsWorld.h"
#include "MoverTestTypes.h"
#include "MoverLog.h"
#include "MoveForwardMode.h"
#include "MoveLibrary/FloorQueryUtils.h"

#include "Components/BoxComponent.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace UE::Mover::Test;

namespace UE::Mover::Test::FallingModeTestUtils
{
	constexpr float CapsuleRadius = 34.0f;
	constexpr float CapsuleHalfHeight = 88.0f;
	const FVector SlabExtent(200.0, 200.0, 50.0);

	FVector CeilingCenter(const double Gap)
	{
		return FVector(0.0, 0.0, CapsuleHalfHeight + Gap + SlabExtent.Z);
	}

	FVector FloorCenter(const double Gap)
	{
		return FVector(0.0, 0.0, -(CapsuleHalfHeight + Gap + SlabExtent.Z));
	}
}

namespace UE::Mover::Test::ZeroProgressRefund
{
	using namespace UE::Mover::Test;
	using namespace UE::Mover::Test::FallingModeTestUtils;
	constexpr float TickDeltaSeconds = 1.0f / 30.0f;
	constexpr float JumpSpeed = 600.0f;
	const FVector Gravity(0.0, 0.0, -980.0);
	constexpr float TouchingGap = 0.05f;
	constexpr float PenetrationDepth = 2.0f;
}

using namespace UE::Mover::Test::ZeroProgressRefund;

void TestCeilingWithoutFloorConsumesTime(const EFallingModeKind ModeKind)
{
	FMoverLogCounter StuckWarnings(LogMover.GetCategoryName(), ELogVerbosity::Warning, TEXT("stuck giving time back"));
	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	TestWorld.AddBlockingBox(CeilingCenter(TouchingGap), SlabExtent);
	TestWorld.AddFallingCharacter(ModeKind, FVector::ZeroVector, FVector(0.0, 0.0, JumpSpeed), ModeKind == EFallingModeKind::Sync);

	// The setup itself must block upward movement at once, or the mode under test never reaches the path being tested
	const FHitResult SetupHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, 10.0));
	REQUIRE(SetupHit.IsValidBlockingHit());
	REQUIRE(SetupHit.Time < 0.05f);

	const FVector StartLocation = TestWorld.GetDefaultSyncState().GetLocation_WorldSpace();

	TestWorld.Tick();

	// Nothing to land on, so the actor keeps falling, but it must not be stuck refunding its time back to itself
	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
	CHECK(StuckWarnings.Get() == 0);

	// Blocked by the ceiling, so it must not still be moving into it. A refunded step leaves the starting velocity untouched.
	const FVector VelocityAfterBlockedStep = TestWorld.GetDefaultSyncState().GetVelocity_WorldSpace();
	INFO("Velocity after the blocked step: " << TCHAR_TO_UTF8(*VelocityAfterBlockedStep.ToString()));
	CHECK(VelocityAfterBlockedStep.Z <= 0.0);

	// From there, gravity takes over and the actor falls away from the ceiling rather than staying pinned to it
	for (int32 TickIdx = 0; TickIdx < 5; ++TickIdx)
	{
		TestWorld.Tick();
	}

	const FMoverDefaultSyncState& FinalSyncState = TestWorld.GetDefaultSyncState();
	INFO("Location after falling: " << TCHAR_TO_UTF8(*FinalSyncState.GetLocation_WorldSpace().ToString()));
	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
	CHECK(FinalSyncState.GetLocation_WorldSpace().Z < StartLocation.Z - 1.0);
	CHECK(FinalSyncState.GetVelocity_WorldSpace().Z < 0.0);
	CHECK(StuckWarnings.Get() == 0);
}


TEST_CASE("Mover::FallingMode::ZeroProgressRefund::CeilingWithoutFloorConsumesTime", "[Mover][FallingMode][UE-233931][UE-414837]")
{
	const EFallingModeKind ModeKind = GENERATE(EFallingModeKind::Sync, EFallingModeKind::Async);
	CAPTURE(ModeKind);
	TestCeilingWithoutFloorConsumesTime(ModeKind);
}

TEST_CASE("Mover::FallingMode::ZeroProgressRefund::AsyncFallingInPenetrationWithoutFloorConsumesTime", "[Mover][FallingMode][UE-233931]")
{
	FMoverLogCounter StuckWarnings(LogMover.GetCategoryName(), ELogVerbosity::Warning, TEXT("stuck giving time back"));
	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	TestWorld.AddBlockingBox(CeilingCenter(-PenetrationDepth), SlabExtent);
	TestWorld.AddFallingCharacter(EFallingModeKind::Async, FVector::ZeroVector, FVector(0.0, 0.0, JumpSpeed));

	const FHitResult SetupHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, 10.0));
	REQUIRE(SetupHit.bBlockingHit);
	REQUIRE(SetupHit.bStartPenetrating);

	TestWorld.Tick();

	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
	CHECK(StuckWarnings.Get() == 0);

	const FVector VelocityAfterBlockedStep = TestWorld.GetDefaultSyncState().GetVelocity_WorldSpace();
	INFO("Velocity after the blocked step: " << TCHAR_TO_UTF8(*VelocityAfterBlockedStep.ToString()));
	CHECK(VelocityAfterBlockedStep.Z <= 0.0);

	// Each later step makes some progress away from the ceiling and then none, so it must use up its time rather than refund it.
	// (How little progress it makes is down to how the async move utilities resolve the initial penetration, not to this.)
	double PreviousZ = TestWorld.GetDefaultSyncState().GetLocation_WorldSpace().Z;
	for (int32 TickIdx = 0; TickIdx < 5; ++TickIdx)
	{
		TestWorld.Tick();

		const double CurrentZ = TestWorld.GetDefaultSyncState().GetLocation_WorldSpace().Z;
		INFO("Step " << TickIdx << ": Z went from " << PreviousZ << " to " << CurrentZ);
		CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
		CHECK(CurrentZ < PreviousZ);
		PreviousZ = CurrentZ;
	}

	CHECK(StuckWarnings.Get() == 0);
}

TEST_CASE("Mover::FallingMode::ZeroProgressRefund::AsyncFallingIntoCeilingAboveWalkableFloorSwitchesToGroundMode", "[Mover][FallingMode][UE-233931]")
{
	FMoverLogCounter StuckWarnings(LogMover.GetCategoryName(), ELogVerbosity::Warning, TEXT("stuck giving time back"));
	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	// A crawlspace: the ceiling right on top of the capsule, and a walkable floor 1cm under it
	constexpr float FloorGap = 1.0f;
	UBoxComponent* Floor = TestWorld.AddBlockingBox(FVector(0.0, 0.0, -(CapsuleHalfHeight + FloorGap + 50.0)), SlabExtent);
	TestWorld.AddBlockingBox(CeilingCenter(TouchingGap), SlabExtent);
	TestWorld.AddFallingCharacter(EFallingModeKind::Async, FVector::ZeroVector, FVector(0.0, 0.0, JumpSpeed));

	const FHitResult SetupCeilingHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, 10.0));
	REQUIRE(SetupCeilingHit.IsValidBlockingHit());
	REQUIRE(SetupCeilingHit.Time < 0.05f);
	const FHitResult SetupFloorHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, -10.0));
	REQUIRE(SetupFloorHit.IsValidBlockingHit());
	REQUIRE(SetupFloorHit.GetComponent() == Floor);

	constexpr float StepSeconds = 1.0f / 30.0f;
	TestWorld.Tick(StepSeconds, /*GroundModeInput*/ 1.0f);

	// It can't move up, but it's standing on a walkable floor, so falling hands over to the ground mode
	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Walking);
	CHECK(StuckWarnings.Get() == 0);

	// Falling used none of the step, so the ground mode gets all of it
	const FVector Location = TestWorld.GetLocation();
	INFO("After the step: " << TCHAR_TO_UTF8(*Location.ToString()));
	CHECK(Location.X == Catch::Approx(TestWorld.GetGroundModeSpeed() * StepSeconds).margin(0.01));

	// The first step also reports the starting mode's activation, so look for the change out of falling specifically
	const TArray<const FMovementModeChangedEventData*> ModeChanges = TestWorld.GetLastEventsOfType<FMovementModeChangedEventData>();
	const FMovementModeChangedEventData* const* ChangeFromFalling = ModeChanges.FindByPredicate([](const FMovementModeChangedEventData* Change)
		{
			return Change->PreviousModeName == DefaultModeNames::Falling;
		});
	REQUIRE(ChangeFromFalling != nullptr);
	CHECK((*ChangeFromFalling)->NewModeName == DefaultModeNames::Walking);

	const TArray<const FLandedEventData*> Landings = TestWorld.GetLastEventsOfType<FLandedEventData>();
	REQUIRE(Landings.Num() == 1);
	CHECK(Landings[0]->NewModeName == DefaultModeNames::Walking);
	CHECK(Landings[0]->HitResult.GetComponent() == Floor);
}

TEST_CASE("Mover::FallingMode::ZeroProgressRefund::AsyncFallingInShallowPenetrationWithoutFloorConsumesTime", "[Mover][FallingMode][UE-233931]")
{
	FMoverLogCounter StuckWarnings(LogMover.GetCategoryName(), ELogVerbosity::Warning, TEXT("stuck giving time back"));
	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	// A shallow overlap exercises the same blocked retry near the contact tolerance, not just the deeper Jira reproduction.
	TestWorld.AddBlockingBox(CeilingCenter(-0.5f), SlabExtent);
	TestWorld.AddFallingCharacter(EFallingModeKind::Async, FVector::ZeroVector, FVector(0.0, 0.0, JumpSpeed));

	const FHitResult SetupHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, 10.0));
	REQUIRE(SetupHit.bBlockingHit);
	REQUIRE(SetupHit.bStartPenetrating);

	const FVector StartLocation = TestWorld.GetDefaultSyncState().GetLocation_WorldSpace();
	TestWorld.Tick();

	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
	CHECK(StuckWarnings.Get() == 0);
	const double VelocityAfterBlockedStepZ = TestWorld.GetDefaultSyncState().GetVelocity_WorldSpace().Z;
	INFO("Vertical velocity after the shallow blocked step: " << VelocityAfterBlockedStepZ);
	CHECK(VelocityAfterBlockedStepZ < JumpSpeed * 0.1f);

	for (int32 TickIdx = 0; TickIdx < 5; ++TickIdx)
	{
		TestWorld.Tick();
	}

	CHECK(TestWorld.GetDefaultSyncState().GetLocation_WorldSpace().Z < StartLocation.Z - 1.0);
	CHECK(StuckWarnings.Get() == 0);
}

TEST_CASE("Mover::FallingMode::ZeroProgressRefund::AsyncFallingIntoCeilingAboveDistantFloorKeepsFalling", "[Mover][FallingMode][UE-233931]")
{
	FMoverLogCounter StuckWarnings(LogMover.GetCategoryName(), ELogVerbosity::Warning, TEXT("stuck giving time back"));
	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	// Blocked by the ceiling at once, over a walkable floor 30cm down: within the floor query's reach (FloorSweepDistance, 40cm by
	// default) but not under its feet, so it must fall onto the floor rather than land in mid-air
	constexpr float FloorGap = 30.0f;
	UBoxComponent* Floor = TestWorld.AddBlockingBox(FVector(0.0, 0.0, -(CapsuleHalfHeight + FloorGap + 50.0)), SlabExtent);
	TestWorld.AddBlockingBox(CeilingCenter(TouchingGap), SlabExtent);
	TestWorld.AddFallingCharacter(EFallingModeKind::Async, FVector::ZeroVector, FVector(0.0, 0.0, JumpSpeed));

	const FHitResult SetupCeilingHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, 10.0));
	REQUIRE(SetupCeilingHit.IsValidBlockingHit());
	REQUIRE(SetupCeilingHit.Time < 0.05f);
	const FHitResult SetupFloorHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, -100.0));
	REQUIRE(SetupFloorHit.GetComponent() == Floor);
	REQUIRE(FMath::IsNearlyEqual(SetupFloorHit.Distance, FloorGap, 1.0f));

	TestWorld.Tick();

	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
	CHECK(TestWorld.GetLastEventsOfType<FLandedEventData>().IsEmpty());
	CHECK(TestWorld.GetDefaultSyncState().GetVelocity_WorldSpace().Z <= 0.0);
	CHECK(StuckWarnings.Get() == 0);

	// From there it falls onto the floor and lands on it
	bool bLanded = false;
	for (int32 TickIdx = 0; TickIdx < 30 && !bLanded; ++TickIdx)
	{
		TestWorld.Tick();
		bLanded = (TestWorld.GetMovementMode() == DefaultModeNames::Walking);
	}

	const double LandedZ = TestWorld.GetDefaultSyncState().GetLocation_WorldSpace().Z;
	INFO("Z when landing: " << LandedZ);
	CHECK(bLanded);
	CHECK(LandedZ < -(FloorGap - 5.0));
	CHECK(StuckWarnings.Get() == 0);
}

// Control: with nothing to collide with, the fixture must drive UFallingMode under gravity
TEST_CASE("Mover::FallingMode::ZeroProgressRefund::SyncFreeFallAppliesGravity", "[Mover][FallingMode][UE-414837]")
{
	FMoverLogCounter StuckWarnings(LogMover.GetCategoryName(), ELogVerbosity::Warning, TEXT("stuck giving time back"));
	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	TestWorld.AddFallingCharacter(EFallingModeKind::Sync, FVector::ZeroVector, FVector(0.0, 0.0, JumpSpeed), true);

	double PreviousVelocityZ = JumpSpeed;
	double PreviousZ = 0.0;
	for (int32 TickIdx = 0; TickIdx < 5; ++TickIdx)
	{
		TestWorld.Tick();

		const FMoverDefaultSyncState& SyncState = TestWorld.GetDefaultSyncState();
		const double VelocityZ = SyncState.GetVelocity_WorldSpace().Z;
		const double Z = SyncState.GetLocation_WorldSpace().Z;
		INFO("Step " << TickIdx << ": velocity Z " << PreviousVelocityZ << " -> " << VelocityZ << ", Z " << PreviousZ << " -> " << Z);
		CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
		CHECK(FMath::IsNearlyEqual(VelocityZ, PreviousVelocityZ + Gravity.Z * TickDeltaSeconds, 0.1));
		CHECK(Z > PreviousZ);
		PreviousVelocityZ = VelocityZ;
		PreviousZ = Z;
	}

	CHECK(StuckWarnings.Get() == 0);
}

// Control: falling onto a walkable floor lands and hands over to the walking mode through the regular hit path
TEST_CASE("Mover::FallingMode::ZeroProgressRefund::SyncFallingOntoFloorLands", "[Mover][FallingMode][UE-414837]")
{
	FMoverLogCounter StuckWarnings(LogMover.GetCategoryName(), ELogVerbosity::Warning, TEXT("stuck giving time back"));
	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	UBoxComponent* Floor = TestWorld.AddBlockingBox(FloorCenter(3.0f), SlabExtent);
	TestWorld.AddFallingCharacter(EFallingModeKind::Sync, FVector::ZeroVector, FVector(0.0, 0.0, -200.0), true);

	TestWorld.Tick();

	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Walking);
	CHECK(TestWorld.ChangedFromFallingToWalking());
	const FLandedEventData* Landing = TestWorld.FindLanding();
	REQUIRE(Landing != nullptr);
	CHECK(Landing->HitResult.GetComponent() == Floor);
	CHECK(StuckWarnings.Get() == 0);
}

// Control: falling into a wall slides down it, so the step makes progress and nothing is refunded indefinitely
TEST_CASE("Mover::FallingMode::ZeroProgressRefund::FallingIntoWallSlidesDown", "[Mover][FallingMode][UE-414837]")
{
	FMoverLogCounter StuckWarnings(LogMover.GetCategoryName(), ELogVerbosity::Warning, TEXT("stuck giving time back"));
	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	// A wall whose face is a little past the capsule's side, and move input pushing the character into it
	constexpr double WallGap = 5.0;
	TestWorld.AddBlockingBox(FVector(CapsuleRadius + WallGap + 50.0, 0.0, 0.0), FVector(50.0, 200.0, 400.0));
	TestWorld.AddFallingCharacter(EFallingModeKind::Sync, FVector::ZeroVector, FVector(300.0, 0.0, -300.0), true);
	

	const FHitResult SetupHit = TestWorld.SweepCharacter(FVector(10.0, 0.0, 0.0));
	REQUIRE(SetupHit.IsValidBlockingHit());
	REQUIRE(FMath::IsNearlyEqual(SetupHit.Distance, WallGap, 0.5));

	double PreviousZ = 0.0;
	for (int32 TickIdx = 0; TickIdx < 5; ++TickIdx)
	{
		TestWorld.Tick(TickDeltaSeconds, 0.0f, FVector(1.0, 0.0, 0.0));

		// Pressed against the wall face (less the pull-back distance kept from it) and still sliding down it
		const FVector Location = TestWorld.GetDefaultSyncState().GetLocation_WorldSpace();
		INFO("Step " << TickIdx << ": Z went from " << PreviousZ << " to " << Location.Z << ", X is " << Location.X);
		CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
		CHECK(Location.X > WallGap - 1.0);
		CHECK(Location.X <= WallGap);
		CHECK(Location.Z < PreviousZ);
		PreviousZ = Location.Z;
	}

	CHECK(StuckWarnings.Get() == 0);
}


TEST_CASE("Mover::FallingMode::ZeroProgressRefund::SyncFallingInPenetrationWithoutFloorConsumesTime", "[Mover][FallingMode][UE-414837]")
{
	FMoverLogCounter StuckWarnings(LogMover.GetCategoryName(), ELogVerbosity::Warning, TEXT("stuck giving time back"));
	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	TestWorld.AddBlockingBox(CeilingCenter(-PenetrationDepth), SlabExtent);
	TestWorld.AddFallingCharacter(EFallingModeKind::Sync, FVector::ZeroVector, FVector(0.0, 0.0, JumpSpeed), true);

	const FHitResult SetupHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, 10.0));
	REQUIRE(SetupHit.bBlockingHit);
	REQUIRE(SetupHit.bStartPenetrating);

	const FVector StartLocation = TestWorld.GetDefaultSyncState().GetLocation_WorldSpace();

	TestWorld.Tick();

	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
	CHECK(StuckWarnings.Get() == 0);

	const FVector VelocityAfterBlockedStep = TestWorld.GetDefaultSyncState().GetVelocity_WorldSpace();
	INFO("Velocity after the blocked step: " << TCHAR_TO_UTF8(*VelocityAfterBlockedStep.ToString()));
	CHECK(VelocityAfterBlockedStep.Z <= 0.0);

	for (int32 TickIdx = 0; TickIdx < 5; ++TickIdx)
	{
		TestWorld.Tick();
	}

	const FMoverDefaultSyncState& FinalSyncState = TestWorld.GetDefaultSyncState();
	INFO("Location after falling: " << TCHAR_TO_UTF8(*FinalSyncState.GetLocation_WorldSpace().ToString()));
	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
	CHECK(FinalSyncState.GetLocation_WorldSpace().Z < StartLocation.Z - PenetrationDepth - 1.0);
	CHECK(FinalSyncState.GetVelocity_WorldSpace().Z < 0.0);
	CHECK(StuckWarnings.Get() == 0);
}

TEST_CASE("Mover::FallingMode::ZeroProgressRefund::SyncFallingIntoCeilingAboveWalkableFloorLands", "[Mover][FallingMode][UE-414837]")
{
	FMoverLogCounter StuckWarnings(LogMover.GetCategoryName(), ELogVerbosity::Warning, TEXT("stuck giving time back"));
	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	// A crawlspace: the ceiling right on top of the capsule, and a walkable floor 1cm under it
	UBoxComponent* Floor = TestWorld.AddBlockingBox(FloorCenter(1.0f), SlabExtent);
	TestWorld.AddBlockingBox(CeilingCenter(TouchingGap), SlabExtent);
	TestWorld.AddFallingCharacter(EFallingModeKind::Sync, FVector::ZeroVector, FVector(0.0, 0.0, JumpSpeed), true);

	const FHitResult SetupCeilingHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, 10.0));
	REQUIRE(SetupCeilingHit.IsValidBlockingHit());
	REQUIRE(SetupCeilingHit.Time < 0.05f);
	const FHitResult SetupFloorHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, -10.0));
	REQUIRE(SetupFloorHit.IsValidBlockingHit());
	REQUIRE(SetupFloorHit.GetComponent() == Floor);

	TestWorld.Tick();

	// It can't move up, but it's standing on a walkable floor, so falling hands over to the walking mode
	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Walking);
	CHECK(TestWorld.ChangedFromFallingToWalking());
	CHECK(StuckWarnings.Get() == 0);

	const FLandedEventData* Landing = TestWorld.FindLanding();
	REQUIRE(Landing != nullptr);
	CHECK(Landing->NewModeName == DefaultModeNames::Walking);
	CHECK(Landing->HitResult.GetComponent() == Floor);

	// Landing cancels the vertical speed it had going into the ceiling
	CHECK(FMath::IsNearlyZero(TestWorld.GetDefaultSyncState().GetVelocity_WorldSpace().Z, 1.0));
}

TEST_CASE("Mover::FallingMode::ZeroProgressRefund::CeilingFallbackLandingDoesNotProjectBlockedVelocityOntoSlope", "[Mover][FallingMode][UE-414837]")
{
	const EFallingModeKind ModeKind = GENERATE(EFallingModeKind::Sync, EFallingModeKind::Async);
	CAPTURE(ModeKind);

	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	// Keep the capsule just above a walkable slope and touching a ceiling so the upward move has no progress.
	constexpr float FloorGap = 2.0f;
	constexpr float SlopeAngleDegrees = 20.0f;
	const FRotator FloorRotation(SlopeAngleDegrees, 0.0f, 0.0f);
	const float CosSlopeAngle = FMath::Cos(FMath::DegreesToRadians(SlopeAngleDegrees));
	const float CapsuleSupportAlongFloorNormal = CapsuleRadius + (CapsuleHalfHeight - CapsuleRadius) * CosSlopeAngle;
	const FVector FloorLocation(0.0, 0.0, -(SlabExtent.Z + CapsuleSupportAlongFloorNormal + FloorGap) / CosSlopeAngle);
	UBoxComponent* Floor = TestWorld.AddBlockingBox(FloorLocation, SlabExtent, FloorRotation);
	TestWorld.AddBlockingBox(CeilingCenter(TouchingGap), SlabExtent);
	TestWorld.AddFallingCharacter(ModeKind, FVector::ZeroVector, FVector(0.0, 0.0, JumpSpeed), /*bUseWalkingGroundMode*/ true);
	TestWorld.SetCancelVerticalSpeedOnLanding(false);

	const FHitResult SetupFloorHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, -10.0));
	REQUIRE(SetupFloorHit.IsValidBlockingHit());
	CHECK(SetupFloorHit.GetComponent() == Floor);
	CHECK(SetupFloorHit.ImpactNormal.Z > 0.71f);
	const FHitResult SetupCeilingHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, 10.0));
	REQUIRE(SetupCeilingHit.IsValidBlockingHit());
	CHECK(SetupCeilingHit.Time < 0.05f);

	// Inspect the falling-mode output before the walking mode can alter its landing velocity later in the same frame.
	FMoverPhysicsTestWorld LandingStepWorld;
	REQUIRE(LandingStepWorld.IsValid());
	LandingStepWorld.AddBlockingBox(FloorLocation, SlabExtent, FloorRotation);
	LandingStepWorld.AddBlockingBox(CeilingCenter(TouchingGap), SlabExtent);
	LandingStepWorld.AddFallingCharacter(ModeKind, FVector::ZeroVector, FVector(0.0, 0.0, JumpSpeed), /*bUseWalkingGroundMode*/ true);
	LandingStepWorld.SetCancelVerticalSpeedOnLanding(false);
	FName LandingStepNextMode;
	float RemainingMs = 0.0f;
	const FVector FallingModeLandingVelocity = LandingStepWorld.SimulateFallingModeStep(TickDeltaSeconds, LandingStepNextMode, RemainingMs);
	CHECK(LandingStepNextMode == DefaultModeNames::Walking);
	CHECK(RemainingMs == Catch::Approx(TickDeltaSeconds * 1000.0f).margin(0.01f));
	INFO("Velocity at the fall-to-walk transition: " << TCHAR_TO_UTF8(*FallingModeLandingVelocity.ToString()));
	CHECK(FallingModeLandingVelocity.Size2D() < 1.0);
	CHECK(FallingModeLandingVelocity.Size() < 1.0);

	TestWorld.Tick();

	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Walking);
	const FLandedEventData* Landing = TestWorld.FindLanding();
	REQUIRE(Landing != nullptr);
	CHECK(Landing->HitResult.GetComponent() == Floor);

	// The ceiling-blocked upward velocity must not be projected onto the slope and handed to walking.
	const FVector LandedVelocity = TestWorld.GetDefaultSyncState().GetVelocity_WorldSpace();
	INFO("Velocity after zero-progress slope landing: " << TCHAR_TO_UTF8(*LandedVelocity.ToString()));
	CHECK(LandedVelocity.Size2D() < 1.0);
	CHECK(LandedVelocity.Size() < 1.0);

	// SweepCharacter must query from the current sync state, not the stale component transform after simulation.
	const FHitResult PostTickFloorHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, -10.0));
	REQUIRE(PostTickFloorHit.IsValidBlockingHit());
	CHECK(PostTickFloorHit.GetComponent() == Floor);
}

TEST_CASE("Mover::FallingMode::ZeroProgressRefund::SyncFallingIntoCeilingAboveDistantFloorKeepsFalling", "[Mover][FallingMode][UE-414837]")
{
	FMoverLogCounter StuckWarnings(LogMover.GetCategoryName(), ELogVerbosity::Warning, TEXT("stuck giving time back"));
	FMoverPhysicsTestWorld TestWorld;
	REQUIRE(TestWorld.IsValid());

	// Blocked by the ceiling at once, over a walkable floor 30cm down: within the floor query's reach (FloorSweepDistance, 40cm by
	// default) but not under its feet, so the blocked step must not land it in mid-air
	constexpr float FloorGap = 30.0f;
	UBoxComponent* Floor = TestWorld.AddBlockingBox(FloorCenter(FloorGap), SlabExtent);
	TestWorld.AddBlockingBox(CeilingCenter(TouchingGap), SlabExtent);
	TestWorld.AddFallingCharacter(EFallingModeKind::Sync, FVector::ZeroVector, FVector(0.0, 0.0, JumpSpeed), true);

	const FHitResult SetupCeilingHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, 10.0));
	REQUIRE(SetupCeilingHit.IsValidBlockingHit());
	REQUIRE(SetupCeilingHit.Time < 0.05f);
	const FHitResult SetupFloorHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, -100.0));
	REQUIRE(SetupFloorHit.GetComponent() == Floor);
	REQUIRE(FMath::IsNearlyEqual(SetupFloorHit.Distance, FloorGap, 1.0f));

	const double StartZ = TestWorld.GetDefaultSyncState().GetLocation_WorldSpace().Z;

	TestWorld.Tick();

	// The blocked step uses its time up without landing. (The next step can still land it where it is: UFallingMode's check for
	// a floor when it starts falling downwards accepts any walkable floor within FloorSweepDistance too.)
	CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
	CHECK(TestWorld.GetLastEventsOfType<FLandedEventData>().IsEmpty());
	CHECK(TestWorld.GetDefaultSyncState().GetVelocity_WorldSpace().Z <= 0.0);
	CHECK(FMath::IsNearlyEqual(TestWorld.GetDefaultSyncState().GetLocation_WorldSpace().Z, StartZ, 0.5));
	CHECK(StuckWarnings.Get() == 0);

}

namespace UE::Mover::Test::FallingHitTime
{
	using namespace UE::Mover::Test;
	using namespace UE::Mover::Test::FallingModeTestUtils;
	constexpr double GravityZ = -980.0;
	constexpr float StepSeconds = 0.1f;
	/**
	 * Fraction of a sweep of length MoveDist that a blocked move is allowed, given the time at which the swept shape touches. Moves stop
	 * short of what they hit by a pull-back distance that depends on the move's length (PullBackHit in PrimitiveComponent.cpp and
	 * AsyncMovementUtils.cpp), so this is the hit time the falling modes see.
	 */
	double PulledBackHitTime(const double TouchTime, const double MoveDist)
	{
		const double TimeBack = FMath::Clamp(0.1, 0.1 / MoveDist, 1.0 / MoveDist) + 0.001;
		return FMath::Clamp(TouchTime - TimeBack, 0.0, 1.0);
	}

	/** Proposed falling velocity for a step of DeltaSeconds that starts at StartVelocity, with no horizontal velocity to decelerate. */
	FVector VerticalVelocityAfterGravity(const double StartVelocityZ, const double DeltaSeconds)
	{
		return FVector(0.0, 0.0, StartVelocityZ + GravityZ * DeltaSeconds);
	}


	const FVector WallExtent(50.0, 200.0, 400.0);

	/** Center of a wall whose face (normal -X) is Gap in front (+X) of a capsule centered at the origin. */
	FVector WallCenter(const double Gap)
	{
		return FVector(CapsuleRadius + Gap + WallExtent.X, 0.0, 0.0);
	}

	// Moving up at this speed over the step, the capsule covers 2cm...
	constexpr double CeilingApproachSpeed = 20.0;
	// ...and the ceiling is in the way about halfway through it (after the pull-back). The speed is low enough for gravity to turn
	// the actor around in the time that's left, so how much time is left shows in where it ends up and how fast it's going.
	constexpr double CeilingGap = 1.2;

	/**
	 * Jumps straight up into a ceiling that blocks the move partway through the step. There is nothing to slide along, so the step uses
	 * the time it took to reach the ceiling at the step's velocity, keeps that velocity, and refunds the rest. The refunded substep
	 * then integrates gravity, turning the actor around, and falls freely.
	 */
	void TestHeadOnCeilingHitPartwayRefundsUnusedTime(const EFallingModeKind ModeKind)
	{
		INFO("Falling mode: " << TCHAR_TO_UTF8(LexToString(ModeKind)));

		const FVector StepVelocity(0.0, 0.0, CeilingApproachSpeed);
		const FVector StepDelta = StepVelocity * StepSeconds;
		// Start fast enough that, after a step's gravity, the actor moves at StepVelocity
		const double StartSpeedZ = StepVelocity.Z - GravityZ * StepSeconds;

		double HitTime = 0.0;
		FVector LocationAfterSplitSteps;
		FVector VelocityAfterSplitSteps;

		// The same motion split into steps that don't hit: up to where the ceiling stops the move, then the rest of the step
		{
			FMoverLogCounter Warnings(LogMover.GetCategoryName(), ELogVerbosity::Warning);
			FMoverPhysicsTestWorld TestWorld;
			REQUIRE(TestWorld.IsValid());
			TestWorld.AddBlockingBox(CeilingCenter(CeilingGap), SlabExtent);

			// Only to measure where the ceiling is
			TestWorld.AddFallingCharacter(ModeKind, FVector::ZeroVector, FVector::ZeroVector);
			const FHitResult SetupHit = TestWorld.SweepCharacter(StepDelta);
			REQUIRE(SetupHit.IsValidBlockingHit());
			HitTime = PulledBackHitTime(SetupHit.Time, StepDelta.Size());
			INFO("Hit time: " << HitTime);
			REQUIRE(HitTime > 0.3);
			REQUIRE(HitTime < 0.7);
		}
		{
			FMoverLogCounter Warnings(LogMover.GetCategoryName(), ELogVerbosity::Warning);
			FMoverPhysicsTestWorld TestWorld;
			REQUIRE(TestWorld.IsValid());
			TestWorld.AddBlockingBox(CeilingCenter(CeilingGap), SlabExtent);

			// Start fast enough to move at StepVelocity during the first part
			const double FirstPartSeconds = HitTime * StepSeconds;
			TestWorld.AddFallingCharacter(ModeKind, FVector::ZeroVector, FVector(0.0, 0.0, StepVelocity.Z - GravityZ * FirstPartSeconds));
			TestWorld.Tick(FirstPartSeconds);

			// Stopped just short of the ceiling without touching it, at the step's velocity
			INFO("After the first part: " << TCHAR_TO_UTF8(*TestWorld.GetLocation().ToString()) << ", velocity " << TCHAR_TO_UTF8(*TestWorld.GetVelocity().ToString()));
			REQUIRE(TestWorld.GetLocation().Z == Catch::Approx(StepDelta.Z * HitTime).margin(0.001));
			REQUIRE(TestWorld.GetVelocity().Z == Catch::Approx(StepVelocity.Z).margin(0.01));

			TestWorld.Tick(StepSeconds - FirstPartSeconds);
			LocationAfterSplitSteps = TestWorld.GetLocation();
			VelocityAfterSplitSteps = TestWorld.GetVelocity();
			CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
			CHECK(Warnings.Get() == 0);
		}

		// The analytic expectation: up at StepVelocity for HitTime of the step, then the rest of the step under gravity from there
		const double RemainingSeconds = (1.0 - HitTime) * StepSeconds;
		const FVector ExpectedVelocity = VerticalVelocityAfterGravity(StepVelocity.Z, RemainingSeconds);
		const FVector ExpectedLocation = StepDelta * HitTime + ExpectedVelocity * RemainingSeconds;
		// The test only means something if the actor turns around and falls away from the ceiling in the refunded time
		REQUIRE(ExpectedVelocity.Z < -10.0);

		INFO("Expected location " << TCHAR_TO_UTF8(*ExpectedLocation.ToString()) << ", velocity " << TCHAR_TO_UTF8(*ExpectedVelocity.ToString()));
		INFO("Split steps location " << TCHAR_TO_UTF8(*LocationAfterSplitSteps.ToString()) << ", velocity " << TCHAR_TO_UTF8(*VelocityAfterSplitSteps.ToString()));
		CHECK(LocationAfterSplitSteps.Z == Catch::Approx(ExpectedLocation.Z).margin(0.01));
		CHECK(VelocityAfterSplitSteps.Z == Catch::Approx(ExpectedVelocity.Z).margin(0.1));

		// The step under test: one step that hits the ceiling partway through
		{
			FMoverLogCounter Warnings(LogMover.GetCategoryName(), ELogVerbosity::Warning);
			FMoverPhysicsTestWorld TestWorld;
			REQUIRE(TestWorld.IsValid());
			TestWorld.AddBlockingBox(CeilingCenter(CeilingGap), SlabExtent);
			TestWorld.AddFallingCharacter(ModeKind, FVector::ZeroVector, FVector(0.0, 0.0, StartSpeedZ));

			TestWorld.Tick(StepSeconds);

			const FVector Location = TestWorld.GetLocation();
			const FVector Velocity = TestWorld.GetVelocity();
			INFO("After the blocked step: " << TCHAR_TO_UTF8(*Location.ToString()) << ", velocity " << TCHAR_TO_UTF8(*Velocity.ToString()));
			CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
			CHECK(Location.Z == Catch::Approx(ExpectedLocation.Z).margin(0.01));
			CHECK(Velocity.Z == Catch::Approx(ExpectedVelocity.Z).margin(0.1));
			CHECK(FVector2D(Location).IsNearlyZero(0.001));
			CHECK(Warnings.Get() == 0);
		}
	}

	TEST_CASE("Mover::FallingMode::HitTime::HeadOnCeilingHitPartwayRefundsUnusedTime", "[Mover][FallingMode][UE-414838]")
	{
		const EFallingModeKind ModeKind = GENERATE(EFallingModeKind::Sync, EFallingModeKind::Async);
		CAPTURE(ModeKind);
		TestHeadOnCeilingHitPartwayRefundsUnusedTime(ModeKind);
	}

	/** Control: with nothing to hit, falling integrates gravity over each whole step (semi-implicit Euler). */
	void TestFreeFallMatchesIntegration(const EFallingModeKind ModeKind)
	{
		INFO("Falling mode: " << TCHAR_TO_UTF8(LexToString(ModeKind)));

		FMoverLogCounter Warnings(LogMover.GetCategoryName(), ELogVerbosity::Warning);
		FMoverPhysicsTestWorld TestWorld;
		REQUIRE(TestWorld.IsValid());
		// The same ceiling as the head-on test, far enough away that this never reaches it
		TestWorld.AddBlockingBox(CeilingCenter(100.0), SlabExtent);

		double ExpectedZ = 0.0;
		double ExpectedVelocityZ = CeilingApproachSpeed - GravityZ * StepSeconds;
		TestWorld.AddFallingCharacter(ModeKind, FVector::ZeroVector, FVector(0.0, 0.0, ExpectedVelocityZ));

		for (int32 StepIdx = 0; StepIdx < 4; ++StepIdx)
		{
			TestWorld.Tick(StepSeconds);

			ExpectedVelocityZ += GravityZ * StepSeconds;
			ExpectedZ += ExpectedVelocityZ * StepSeconds;

			INFO("Step " << StepIdx << ": " << TCHAR_TO_UTF8(*TestWorld.GetLocation().ToString()) << ", velocity " << TCHAR_TO_UTF8(*TestWorld.GetVelocity().ToString()));
			CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
			CHECK(TestWorld.GetLocation().Z == Catch::Approx(ExpectedZ).margin(0.001));
			CHECK(TestWorld.GetVelocity().Z == Catch::Approx(ExpectedVelocityZ).margin(0.01));
		}

		CHECK(Warnings.Get() == 0);
	}

	TEST_CASE("Mover::FallingMode::HitTime::FreeFallMatchesIntegration", "[Mover][FallingMode][UE-414838]")
	{
		const EFallingModeKind ModeKind = GENERATE(EFallingModeKind::Sync, EFallingModeKind::Async);
		CAPTURE(ModeKind);
		TestFreeFallMatchesIntegration(ModeKind);
	}

	/**
	 * Control: falling at an angle into a vertical wall, the step moves to the wall, then slides along it for the rest of the step. All of
	 * the step is used, whatever the hit time, so the result is the move up to the wall plus the rest of the move projected onto it.
	 * A WallGap under the pull-back distance is a hit right at the start of the step.
	 */
	void TestAngledWallHitSlidesForRestOfStep(const EFallingModeKind ModeKind, const double WallGap)
	{
		INFO("Falling mode: " << TCHAR_TO_UTF8(LexToString(ModeKind)) << ", wall gap " << WallGap);

		const FVector StartVelocity(200.0, 0.0, 0.0);
		const FVector MoveIntent(1.0, 0.0, 0.0);

		// The same motion without the wall, for the step's unobstructed move and velocity (which include air deceleration)
		FVector StepDelta;
		{
			FMoverLogCounter Warnings(LogMover.GetCategoryName(), ELogVerbosity::Warning);
			FMoverPhysicsTestWorld TestWorld;
			REQUIRE(TestWorld.IsValid());
			TestWorld.AddFallingCharacter(ModeKind, FVector::ZeroVector, StartVelocity);
			TestWorld.Tick(StepSeconds, 0.0f, MoveIntent);

			StepDelta = TestWorld.GetLocation();
			INFO("Unobstructed step: " << TCHAR_TO_UTF8(*StepDelta.ToString()) << ", velocity " << TCHAR_TO_UTF8(*TestWorld.GetVelocity().ToString()));
			REQUIRE(TestWorld.GetVelocity().Equals(StepDelta / StepSeconds, 0.01));
			REQUIRE(StepDelta.X > WallGap + 1.0);
			REQUIRE(StepDelta.Z < 0.0);
			CHECK(Warnings.Get() == 0);
		}

		FMoverLogCounter Warnings(LogMover.GetCategoryName(), ELogVerbosity::Warning);
		FMoverPhysicsTestWorld TestWorld;
		REQUIRE(TestWorld.IsValid());
		TestWorld.AddBlockingBox(WallCenter(WallGap), WallExtent);
		TestWorld.AddFallingCharacter(ModeKind, FVector::ZeroVector, StartVelocity);

		const FHitResult SetupHit = TestWorld.SweepCharacter(StepDelta);
		REQUIRE(SetupHit.IsValidBlockingHit());
		REQUIRE(SetupHit.ImpactNormal.Equals(FVector(-1.0, 0.0, 0.0), 0.001));
		const double HitTime = PulledBackHitTime(SetupHit.Time, StepDelta.Size());
		INFO("Hit time: " << HitTime);
		if (WallGap > 1.0)
		{
			REQUIRE(HitTime > 0.3);
			REQUIRE(HitTime < 0.7);
		}
		else
		{
			REQUIRE(HitTime == 0.0);
		}

		TestWorld.Tick(StepSeconds, 0.0f, MoveIntent);

		// Sliding along the wall drops the move's component into the wall and keeps the rest
		const FVector ExpectedLocation = StepDelta * HitTime + FVector(0.0, StepDelta.Y, StepDelta.Z) * (1.0 - HitTime);
		const FVector ExpectedVelocity = ExpectedLocation / StepSeconds;

		const FVector Location = TestWorld.GetLocation();
		const FVector Velocity = TestWorld.GetVelocity();
		INFO("Expected location " << TCHAR_TO_UTF8(*ExpectedLocation.ToString()) << ", velocity " << TCHAR_TO_UTF8(*ExpectedVelocity.ToString()));
		INFO("After the blocked step: " << TCHAR_TO_UTF8(*Location.ToString()) << ", velocity " << TCHAR_TO_UTF8(*Velocity.ToString()));
		CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
		CHECK(Location.X == Catch::Approx(ExpectedLocation.X).margin(0.01));
		CHECK(Location.Y == Catch::Approx(ExpectedLocation.Y).margin(0.001));
		CHECK(Location.Z == Catch::Approx(ExpectedLocation.Z).margin(0.001));
		CHECK(Velocity.X == Catch::Approx(ExpectedVelocity.X).margin(0.1));
		CHECK(Velocity.Z == Catch::Approx(ExpectedVelocity.Z).margin(0.01));
		CHECK(Warnings.Get() == 0);
	}

	// About halfway through the step's move, after the pull-back
	constexpr double WallGapForHitPartway = 17.0;

	TEST_CASE("Mover::FallingMode::HitTime::AngledWallHitPartwaySlidesForRestOfStep", "[Mover][FallingMode][UE-414838]")
	{
		const EFallingModeKind ModeKind = GENERATE(EFallingModeKind::Sync, EFallingModeKind::Async);
		CAPTURE(ModeKind);
		TestAngledWallHitSlidesForRestOfStep(ModeKind, WallGapForHitPartway);
	}

	TEST_CASE("Mover::FallingMode::HitTime::AngledWallHitAtStartSlidesForWholeStep", "[Mover][FallingMode][UE-414838]")
	{
		const EFallingModeKind ModeKind = GENERATE(EFallingModeKind::Sync, EFallingModeKind::Async);
		CAPTURE(ModeKind);
		TestAngledWallHitSlidesForRestOfStep(ModeKind, 0.05);
	}

	// Control: jumping straight into a ceiling that blocks the move at once. A hit time of 0 counted twice is still 0. Async only: the
	// sync mode refunds such steps in full, which is a separate issue.
	TEST_CASE("Mover::FallingMode::HitTime::AsyncHeadOnCeilingHitAtStartStopsAtCeiling", "[Mover][FallingMode][UE-414838]")
	{
		FMoverLogCounter Warnings(LogMover.GetCategoryName(), ELogVerbosity::Warning);
		FMoverPhysicsTestWorld TestWorld;
		REQUIRE(TestWorld.IsValid());
		TestWorld.AddBlockingBox(CeilingCenter(0.05), SlabExtent);
		TestWorld.AddFallingCharacter(EFallingModeKind::Async, FVector::ZeroVector, FVector(0.0, 0.0, CeilingApproachSpeed - GravityZ * StepSeconds));

		const FHitResult SetupHit = TestWorld.SweepCharacter(FVector(0.0, 0.0, CeilingApproachSpeed * StepSeconds));
		REQUIRE(SetupHit.IsValidBlockingHit());
		REQUIRE(PulledBackHitTime(SetupHit.Time, CeilingApproachSpeed * StepSeconds) == 0.0);

		TestWorld.Tick(StepSeconds);

		INFO("After the blocked step: " << TCHAR_TO_UTF8(*TestWorld.GetLocation().ToString()) << ", velocity " << TCHAR_TO_UTF8(*TestWorld.GetVelocity().ToString()));
		CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Falling);
		CHECK(TestWorld.GetLocation().IsNearlyZero(0.001));
		CHECK(TestWorld.GetVelocity().IsNearlyZero(0.001));
		CHECK(Warnings.Get() == 0);
	}

	/**
	 * Control: falling straight down onto a walkable floor that is reached partway through the step. Falling lands, using only the time
	 * it took to reach the floor, and refunds the rest to the ground mode. The stand-in ground mode moves forward at a known speed, so how
	 * far it moves shows how much time it was given.
	 */
	void TestLandingPartwayRefundsRestToGroundMode(const EFallingModeKind ModeKind)
	{
		INFO("Falling mode: " << TCHAR_TO_UTF8(LexToString(ModeKind)));

		constexpr double FloorGap = 10.0;
		const FVector StepVelocity(0.0, 0.0, -200.0);
		const FVector StepDelta = StepVelocity * StepSeconds;

		FMoverLogCounter Warnings(LogMover.GetCategoryName(), ELogVerbosity::Warning);
		FMoverPhysicsTestWorld TestWorld;
		REQUIRE(TestWorld.IsValid());
		UBoxComponent* Floor = TestWorld.AddBlockingBox(FloorCenter(FloorGap), SlabExtent);
		TestWorld.AddFallingCharacter(ModeKind, FVector::ZeroVector, FVector(0.0, 0.0, StepVelocity.Z - GravityZ * StepSeconds));

		const FHitResult SetupHit = TestWorld.SweepCharacter(StepDelta);
		REQUIRE(SetupHit.IsValidBlockingHit());
		REQUIRE(SetupHit.GetComponent() == Floor);
		const double HitTime = PulledBackHitTime(SetupHit.Time, StepDelta.Size());
		INFO("Hit time: " << HitTime);
		REQUIRE(HitTime > 0.3);
		REQUIRE(HitTime < 0.7);

		TestWorld.Tick(StepSeconds, /*GroundModeInput*/ 1.0f);

		const FVector Location = TestWorld.GetLocation();
		INFO("After landing: " << TCHAR_TO_UTF8(*Location.ToString()) << ", velocity " << TCHAR_TO_UTF8(*TestWorld.GetVelocity().ToString()));
		CHECK(TestWorld.GetMovementMode() == DefaultModeNames::Walking);

		const TArray<const FLandedEventData*> Landings = TestWorld.GetLastEventsOfType<FLandedEventData>();
		REQUIRE(Landings.Num() == 1);
		CHECK(Landings[0]->HitResult.GetComponent() == Floor);

		// Resting on the floor, kept within the floor distance band (falling adjusts its height above the floor when it lands)
		const double FloorTopZ = -(CapsuleHalfHeight + FloorGap);
		CHECK(Location.Z - CapsuleHalfHeight - FloorTopZ > 0.0);
		CHECK(Location.Z - CapsuleHalfHeight - FloorTopZ < UE::FloorQueryUtility::MAX_FLOOR_DIST + 0.01);

		// The ground mode had the rest of the step after the landing
		const double ExpectedGroundSeconds = (1.0 - HitTime) * StepSeconds;
		CHECK(Location.X == Catch::Approx(TestWorld.GetGroundModeSpeed() * ExpectedGroundSeconds).margin(0.01));
		CHECK(Warnings.Get() == 0);
	}

	TEST_CASE("Mover::FallingMode::HitTime::LandingPartwayRefundsRestToGroundMode", "[Mover][FallingMode][UE-414838]")
	{
		const EFallingModeKind ModeKind = GENERATE(EFallingModeKind::Sync, EFallingModeKind::Async);
		CAPTURE(ModeKind);
		TestLandingPartwayRefundsRestToGroundMode(ModeKind);
	}
}
