// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AlphaBlend.h"
#include "Curves/CurveFloat.h"
#include "UAFLayeringCommonTypes.h"
#include "UAFLayeringUtils.h"

namespace UE::UAF::Tests
{
	namespace LayeringBlendHelpers
	{
		// A zero blend time completes immediately on Reset()
		FAlphaBlend CreateCompletedBlend()
		{
			return FAlphaBlend(0.0f);
		}

		// Builds a "currently blending out" state
		FAlphaBlend CreateBlendBlendingOut(float InBlendTime)
		{
			FAlphaBlend Blend(InBlendTime);
			Blend.SetValueRange(1.0f, 0.0f);
			Blend.SetAlpha(0.0f);
			return Blend;
		}

		// Builds a fully-blended-out-at-zero state: complete
		// Represents a layer that has finished blending out (effective weight 0) with no active blend.
		FAlphaBlend CreateBlendCompletedAtZero()
		{
			FAlphaBlend Blend(0.2f);
			Blend.SetValueRange(0.0f, 0.0f);
			Blend.SetAlpha(1.0f);
			return Blend;
		}
	}

	using namespace UE::UAF::Layering;

	// ------------------------------------------------------------------
	// Blend curve / blend option resolution
	// ------------------------------------------------------------------

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.BlendOptionFromProperty", "[UAF][UAFLayering][unit][MustPass]")
	{
		// No curve bound -> blend option is taken from the BlendOption property.
		FUAFLayerBlendData Data;
		FUAFLayerProperties Props;
		Props.BlendOption.SetConstantValue(EAlphaBlendOption::Cubic);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.AlphaBlend.GetCustomCurve() == nullptr);
		REQUIRE(Data.AlphaBlend.GetBlendOption() == EAlphaBlendOption::Cubic);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.BlendCurveForcesCustom", "[UAF][UAFLayering][unit][MustPass]")
	{
		// A curve bound -> the curve is applied and the blend option is forced to Custom, regardless of the BlendOption property value.
		UCurveFloat* Curve = NewObject<UCurveFloat>(GetTransientPackage());

		FUAFLayerBlendData Data;
		FUAFLayerProperties Props;
		Props.BlendCurve.SetConstantValue(Curve);
		Props.BlendOption.SetConstantValue(EAlphaBlendOption::Sinusoidal); 

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.AlphaBlend.GetCustomCurve() == Curve);
		REQUIRE(Data.AlphaBlend.GetBlendOption() == EAlphaBlendOption::Custom);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.ClearingCurveRestoresOption", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Clearing a previously-set curve -> custom curve is cleared and the blend option falls back to the property.
		UCurveFloat* Curve = NewObject<UCurveFloat>(GetTransientPackage());

		FUAFLayerBlendData Data;
		Data.AlphaBlend.SetCustomCurve(Curve);
		Data.AlphaBlend.SetBlendOption(EAlphaBlendOption::Custom);

		FUAFLayerProperties Props; 
		Props.BlendOption.SetConstantValue(EAlphaBlendOption::QuadraticInOut);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.AlphaBlend.GetCustomCurve() == nullptr);
		REQUIRE(Data.AlphaBlend.GetBlendOption() == EAlphaBlendOption::QuadraticInOut);
	}

	// ------------------------------------------------------------------
	// Blend in / out time
	// ------------------------------------------------------------------

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.BlendInTimePropagatesWhileBlendingIn", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Changing the blend-in time updates the cached time and because we are blending in propagates onto the active alpha blend.
		FUAFLayerBlendData Data;
		FUAFLayerProperties Props;
		Props.BlendInTime.SetConstantValue(0.5f);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.LayerBlendInTime == 0.5f);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.5f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.BlendInTimeDoesNotRetimeCompletedBlend", "[UAF][UAFLayering][unit][MustPass]")
	{
		// If the blend has already completed there is no in-progress blend to retime, so only the
		// cached value updates - the alpha blend time is left untouched.
		FUAFLayerBlendData Data;
		Data.AlphaBlend = LayeringBlendHelpers::CreateCompletedBlend(); 
		FUAFLayerProperties Props;
		Props.BlendInTime.SetConstantValue(0.5f);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.LayerBlendInTime == 0.5f);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.0f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.BlendOutTimePropagatesWhileBlendingOut", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Changing the blend-out time updates the cached time and, because we are blending out
		// (not complete, desired value <= 0), propagates onto the active alpha blend.
		FUAFLayerBlendData Data;
		Data.AlphaBlend = LayeringBlendHelpers::CreateBlendBlendingOut(1.0f); 
		FUAFLayerProperties Props;
		Props.BlendOutTime.SetConstantValue(0.75f);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.LayerBlendOutTime == 0.75f);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.75f);
	}

	// ------------------------------------------------------------------
	// Target layer weight
	// ------------------------------------------------------------------

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.WeightSnapsWhenComplete", "[UAF][UAFLayering][unit][MustPass]")
	{
		// When the layer is fully settled, a new desired weight is applied directly:
		// the desired value is retargeted and alpha snapped to 1.
		FUAFLayerBlendData Data;
		Data.AlphaBlend = LayeringBlendHelpers::CreateCompletedBlend();
		FUAFLayerProperties Props;
		Props.DesiredLayerWeight.SetConstantValue(0.5f);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.TargetLayerWeight == 0.5f);
		REQUIRE(Data.AlphaBlend.GetAlpha() == 1.0f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 0.5f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.WeightRescalesRangeWhileBlendingIn", "[UAF][UAFLayering][unit][MustPass]")
	{
		// While blending in (desired value > 0), a new desired weight rescales the value range to (0, target)
		// so the in-progress blend lands on the new weight.
		FUAFLayerBlendData Data; 
		FUAFLayerProperties Props;
		Props.DesiredLayerWeight.SetConstantValue(0.8f);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.TargetLayerWeight == 0.8f);
		REQUIRE(Data.AlphaBlend.GetBeginValue() == 0.0f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 0.8f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.WeightRescalesRangeWhileBlendingOut", "[UAF][UAFLayering][unit][MustPass]")
	{
		// While blending out (desired value <= 0), a new desired weight rescales the value range to (target, 0)
		// so the layer continues blending toward zero from the new weight.
		FUAFLayerBlendData Data;
		Data.AlphaBlend = LayeringBlendHelpers::CreateBlendBlendingOut(1.0f); // desired 0, not complete
		
		FUAFLayerProperties Props;
		Props.DesiredLayerWeight.SetConstantValue(0.3f);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.TargetLayerWeight == 0.3f);
		REQUIRE(Data.AlphaBlend.GetBeginValue() == 0.3f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 0.0f);
	}

	// ------------------------------------------------------------------
	// Layer activation / deactivation
	// ------------------------------------------------------------------

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.DisablingBlendsOutFromCurrentWeight", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Disabling an enabled layer starts a blend out: uses the blend-out time and a (current weight -> 0) range.
		FUAFLayerBlendData Data;
		Data.bLayerEnabled = true;
		Data.EffectiveLayerWeight = 1.0f;
		
		FUAFLayerProperties Props;
		Props.BlendOutTime.SetConstantValue(0.4f); 
		Props.LayerEnabled.SetConstantValue(false);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerEnabled == false);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.4f);
		REQUIRE(Data.AlphaBlend.GetBeginValue() == 1.0f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 0.0f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.EnablingBlendsInTowardTargetWeight", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Enabling a disabled layer starts a blend in: uses the blend-in time and a (current weight -> target) range.
		FUAFLayerBlendData Data;
		Data.bLayerEnabled = false;
		Data.EffectiveLayerWeight = 0.0f;
		Data.TargetLayerWeight = 1.0f;
		
		FUAFLayerProperties Props;
		Props.BlendInTime.SetConstantValue(0.6f); 
		Props.LayerEnabled.SetConstantValue(true);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerEnabled == true);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.6f);
		REQUIRE(Data.AlphaBlend.GetBeginValue() == 0.0f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 1.0f);
	}

	// ------------------------------------------------------------------
	// Blending up from a settled weight of 0 toward 1 (full lifecycle)
	// ------------------------------------------------------------------

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.RaisingWeightFromZeroSnapsWhenComplete", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Layer settled at desired/effective weight 0 with no active blend, then DesiredLayerWeight rises 0 -> 1
		// while the layer stays enabled. This hits the weight branch's IsComplete() path, which retargets the
		// desired value and snaps alpha to 1 - the effective weight jumps straight to 1 (no gradual ramp).
		FUAFLayerBlendData Data;
		Data.bLayerEnabled = true;
		Data.EffectiveLayerWeight = 0.0f;
		Data.TargetLayerWeight = 0.0f;
		Data.AlphaBlend = LayeringBlendHelpers::CreateBlendCompletedAtZero();

		REQUIRE(Data.AlphaBlend.IsComplete());

		FUAFLayerProperties Props;
		Props.LayerEnabled.SetConstantValue(true);
		Props.DesiredLayerWeight.SetConstantValue(1.0f);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.TargetLayerWeight == 1.0f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 1.0f);
		REQUIRE(Data.AlphaBlend.GetAlpha() == 1.0f);
		REQUIRE(Data.AlphaBlend.GetBlendedValue() == 1.0f);

		// A subsequent tick caches the full weight onto the layer.
		FUAFLayeringUtils::UpdateLayerBlend(Data, 0.016f);
		REQUIRE(Data.EffectiveLayerWeight == 1.0f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.EnablingFromZeroRampsUpToOne", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Layer settled disabled at effective weight 0 with target weight 1, then it is enabled. 
		// The activation branch sets a (0 -> 1) range over the blend-in time, producing a genuine gradual ramp. 
		// We then tick UpdateLayerBlend to confirm the effective weight actually climbs from 0 toward 1 and lands exactly on 1.
		FUAFLayerBlendData Data;
		Data.bLayerEnabled = false;
		Data.EffectiveLayerWeight = 0.0f;
		Data.TargetLayerWeight = 1.0f;
		Data.LayerBlendInTime = 1.0f;
		Data.AlphaBlend = LayeringBlendHelpers::CreateBlendCompletedAtZero();

		FUAFLayerProperties Props;
		Props.BlendInTime.SetConstantValue(1.0f);
		Props.LayerEnabled.SetConstantValue(true);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		// Blend is armed for a 0 -> 1 ramp over the blend-in time but has not advanced yet.
		REQUIRE(Data.bLayerEnabled == true);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 1.0f);
		REQUIRE(Data.AlphaBlend.GetBeginValue() == 0.0f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 1.0f);
		REQUIRE_FALSE(Data.AlphaBlend.IsComplete());

		// Halfway through the blend the effective weight should be strictly between 0 and 1.
		FUAFLayeringUtils::UpdateLayerBlend(Data, 0.5f);
		REQUIRE(Data.EffectiveLayerWeight > 0.0f);
		REQUIRE(Data.EffectiveLayerWeight < 1.0f);

		// Completing the blend lands exactly on the target weight of 1.
		FUAFLayeringUtils::UpdateLayerBlend(Data, 0.5f);
		REQUIRE(Data.AlphaBlend.IsComplete());
		REQUIRE(Data.EffectiveLayerWeight == 1.0f);
	}

	// ------------------------------------------------------------------
	// No-op / non-mutation guarantees
	// ------------------------------------------------------------------

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.MatchingPropertiesAreNonMutating", "[UAF][UAFLayering][unit][MustPass]")
	{
		// When every property already matches the cached state there is no activation/weight change, and UpdateLayerBlendData never touches EffectiveLayerWeight
		FUAFLayerBlendData Data;
		Data.bLayerEnabled = true;
		Data.EffectiveLayerWeight = 0.42f;
		Data.TargetLayerWeight = 1.0f;
		Data.LayerBlendInTime = 0.0f;
		Data.LayerBlendOutTime = 0.0f;

		FUAFLayerProperties Props; // all defaults match the data above

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerEnabled == true);
		REQUIRE(Data.TargetLayerWeight == 1.0f);
		REQUIRE(Data.EffectiveLayerWeight == 0.42f);
	}

	// ------------------------------------------------------------------
	// Content suspension
	// ------------------------------------------------------------------

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.SuspensionBlendsOutEnabledLayerWithItsBlendTime", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Suspending an enabled layer -> blends out over the suspension's blend time.
		FUAFLayerBlendData Data;
		Data.bHasUpdated = true;
		FUAFLayerProperties Props;
		Props.BlendOutTime.SetConstantValue(0.4f);

		Data.bContentRequestsSuspension = true;
		Data.ContentBlendTime = 0.25f;

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerEnabled == false);
		REQUIRE(Data.bLayerSuspended == true);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.25f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 0.0f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.FirstUpdateSnapsToContentSuspension", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Content that is inactive on the first update -> the layer snaps out, ignoring both blend times.
		FUAFLayerBlendData Data;
		FUAFLayerProperties Props;
		Props.BlendOutTime.SetConstantValue(0.4f);

		Data.bContentRequestsSuspension = true;
		Data.ContentBlendTime = 0.25f;

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerSuspended == true);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.0f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 0.0f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.SuspensionWithoutBlendTimeUsesLayerBlendOutTime", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Suspending without a suspension blend time -> blends out over the layer's blend out time.
		FUAFLayerBlendData Data;
		Data.bHasUpdated = true;
		FUAFLayerProperties Props;
		Props.BlendOutTime.SetConstantValue(0.4f);

		Data.bContentRequestsSuspension = true;

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerSuspended == true);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.4f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.LiftingSuspensionBlendsInWithItsBlendTime", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Lifting a suspension with LayerEnabled true -> blends in over the suspension's blend time.
		FUAFLayerBlendData Data;
		Data.bHasUpdated = true;
		Data.bLayerEnabled = false;
		Data.bLayerSuspended = true;
		Data.EffectiveLayerWeight = 0.0f;
		FUAFLayerProperties Props;
		Props.LayerEnabled.SetConstantValue(true);
		Props.BlendInTime.SetConstantValue(0.6f);

		Data.ContentBlendTime = 0.3f;

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerEnabled == true);
		REQUIRE(Data.bLayerSuspended == false);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.3f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 1.0f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.LiftingSuspensionKeepsLayerDisabledByBinding", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Lifting a suspension with LayerEnabled false -> the layer stays disabled and its blend out is untouched.
		FUAFLayerBlendData Data;
		Data.bLayerEnabled = false;
		Data.bLayerSuspended = true;
		Data.EffectiveLayerWeight = 0.5f;
		Data.AlphaBlend = LayeringBlendHelpers::CreateBlendBlendingOut(0.2f);
		FUAFLayerProperties Props;
		Props.LayerEnabled.SetConstantValue(false);

		Data.ContentBlendTime = 1.0f;

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerEnabled == false);
		REQUIRE(Data.bLayerSuspended == false);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.2f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 0.0f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.LiftingSuspensionWithoutBlendTimeUsesLayerBlendInTime", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Lifting a suspension without a suspension blend time -> blends in over the layer's blend in time.
		FUAFLayerBlendData Data;
		Data.bHasUpdated = true;
		Data.bLayerEnabled = false;
		Data.bLayerSuspended = true;
		Data.EffectiveLayerWeight = 0.0f;
		FUAFLayerProperties Props;
		Props.LayerEnabled.SetConstantValue(true);
		Props.BlendInTime.SetConstantValue(0.6f);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerEnabled == true);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.6f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.DisabledBindingIgnoresSuspensionAndItsBlendTime", "[UAF][UAFLayering][unit][MustPass]")
	{
		// LayerEnabled false -> the suspension is ignored, the layer blends out over its own time and is not kept alive.
		FUAFLayerBlendData Data;
		FUAFLayerProperties Props;
		Props.LayerEnabled.SetConstantValue(false);
		Props.BlendOutTime.SetConstantValue(0.4f);

		Data.bContentRequestsSuspension = true;
		Data.ContentBlendTime = 0.25f;

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerEnabled == false);
		REQUIRE(Data.bLayerSuspended == false);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.4f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.ReenablingBindingUsesLayerBlendInTime", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Re-enabling via LayerEnabled -> blends in over the layer's blend in time, even with a suspension blend time present.
		FUAFLayerBlendData Data;
		Data.bLayerEnabled = false;
		Data.EffectiveLayerWeight = 0.0f;
		FUAFLayerProperties Props;
		Props.BlendInTime.SetConstantValue(0.6f);

		Data.ContentBlendTime = 0.3f;

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerEnabled == true);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.6f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.ContentWithoutContentStateLiftsSuspension", "[UAF][UAFLayering][unit][MustPass]")
	{
		// No content suspension -> the suspension is lifted and the layer blends in over its own blend in time.
		FUAFLayerBlendData Data;
		Data.bHasUpdated = true;
		Data.bLayerEnabled = false;
		Data.bLayerSuspended = true;
		Data.EffectiveLayerWeight = 0.0f;
		FUAFLayerProperties Props;
		Props.LayerEnabled.SetConstantValue(true);
		Props.BlendInTime.SetConstantValue(0.6f);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerEnabled == true);
		REQUIRE(Data.bLayerSuspended == false);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.6f);
		REQUIRE(Data.AlphaBlend.GetDesiredValue() == 1.0f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.RepeatedSuspensionDoesNotRestartBlend", "[UAF][UAFLayering][unit][MustPass]")
	{
		// Repeating the same suspension -> the in-progress blend out is left alone.
		FUAFLayerBlendData Data;
		Data.bLayerEnabled = false;
		Data.bLayerSuspended = true;
		Data.EffectiveLayerWeight = 0.5f;
		Data.AlphaBlend = LayeringBlendHelpers::CreateBlendBlendingOut(0.2f);
		FUAFLayerProperties Props;

		Data.bContentRequestsSuspension = true;
		Data.ContentBlendTime = 1.0f;

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.bLayerEnabled == false);
		REQUIRE(Data.bLayerSuspended == true);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.2f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.SuspendedLayerStaysAtZeroWhenWeightChanges", "[UAF][UAFLayering][unit][MustPass]")
	{
		// A suspended layer that finished blending out -> a new desired weight does not pop it back in.
		FUAFLayerBlendData Data;
		Data.bHasUpdated = true;
		Data.bLayerEnabled = false;
		Data.bLayerSuspended = true;
		Data.bContentRequestsSuspension = true;
		Data.EffectiveLayerWeight = 0.0f;
		Data.AlphaBlend = LayeringBlendHelpers::CreateBlendCompletedAtZero();
		FUAFLayerProperties Props;
		Props.DesiredLayerWeight.SetConstantValue(0.5f);

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);
		FUAFLayeringUtils::UpdateLayerBlend(Data, 0.016f);

		REQUIRE(Data.TargetLayerWeight == 0.5f);
		REQUIRE(Data.EffectiveLayerWeight == 0.0f);
		REQUIRE(Data.AlphaBlend.IsComplete());
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.BlendTimeBindingDoesNotRetimeContentBlend", "[UAF][UAFLayering][unit][MustPass]")
	{
		// The layer blend out time changes during a blend out the content timed -> the content's blend time is kept.
		FUAFLayerBlendData Data;
		Data.bHasUpdated = true;
		Data.AlphaBlend = LayeringBlendHelpers::CreateCompletedBlend();
		FUAFLayerProperties Props;
		Props.BlendOutTime.SetConstantValue(0.4f);

		Data.bContentRequestsSuspension = true;
		Data.ContentBlendTime = 0.25f;

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);
		FUAFLayeringUtils::UpdateLayerBlend(Data, 0.1f);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.25f);
		REQUIRE_FALSE(Data.AlphaBlend.IsComplete());

		Props.BlendOutTime.SetConstantValue(0.8f);
		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.LayerBlendOutTime == 0.8f);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.25f);
	}

	TEST_CASE("FUAFLayeringUtils::UpdateLayerBlendData.BlendTimeBindingRetimesContentBlendWithoutBlendTime", "[UAF][UAFLayering][unit][MustPass]")
	{
		// The content suspends the layer without a blend time of its own -> the layer blend out time still retimes it.
		FUAFLayerBlendData Data;
		Data.bHasUpdated = true;
		Data.AlphaBlend = LayeringBlendHelpers::CreateCompletedBlend();
		FUAFLayerProperties Props;
		Props.BlendOutTime.SetConstantValue(0.4f);

		Data.bContentRequestsSuspension = true;

		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);
		FUAFLayeringUtils::UpdateLayerBlend(Data, 0.1f);
		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.4f);
		REQUIRE_FALSE(Data.AlphaBlend.IsComplete());

		Props.BlendOutTime.SetConstantValue(0.8f);
		FUAFLayeringUtils::UpdateLayerBlendData(Data, Props, nullptr);

		REQUIRE(Data.AlphaBlend.GetBlendTime() == 0.8f);
	}
}
