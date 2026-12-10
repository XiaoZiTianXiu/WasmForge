// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"

#include "AnimNextExecuteContext.h"
#include "AnimNode/RigUnit_UAFGetScaledDeltaTime.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

namespace
{

constexpr float FrameDelta = 0.1f;

FRigUnit_UAFGetScaledDeltaTime ExecuteGetScaledDeltaTime()
{
	FRigUnit_UAFGetScaledDeltaTime Unit;
	FAnimNextExecuteContext ExecuteContext;
	Unit.Execute(ExecuteContext);
	return Unit;
}

} // namespace

TEST_CLASS(FUAFGetScaledDeltaTimeTests, "Animation.UAF.Functional")
{
	TEST_METHOD(DuringUpdate_ReturnsTheUpdateDelta)
	{
		UE::UAF::FUAFAnimNodeReferenceCollector GCReferences;
		UE::UAF::FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, FrameDelta);

		const FRigUnit_UAFGetScaledDeltaTime Unit = ExecuteGetScaledDeltaTime();
		ASSERT_THAT(IsTrue(Unit.bValid));
		ASSERT_THAT(IsNear(Unit.ScaledDeltaTime, FrameDelta, UE_KINDA_SMALL_NUMBER));
	}

	TEST_METHOD(UnderAPlayRate_ReturnsTheScaledDelta)
	{
		UE::UAF::FUAFAnimNodeReferenceCollector GCReferences;
		UE::UAF::FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, FrameDelta);

		// Nested play rates multiply, as for a branch in slow motion under a transition
		Context.PushPlayRate(2.0f);
		Context.PushPlayRate(0.25f);
		const FRigUnit_UAFGetScaledDeltaTime Unit = ExecuteGetScaledDeltaTime();
		Context.PopPlayRate();
		Context.PopPlayRate();

		ASSERT_THAT(IsTrue(Unit.bValid));
		ASSERT_THAT(IsNear(Unit.ScaledDeltaTime, FrameDelta * 0.5f, UE_KINDA_SMALL_NUMBER));
		ASSERT_THAT(IsNear(Context.GetUpdateDeltaTime(), FrameDelta, UE_KINDA_SMALL_NUMBER));
	}

	TEST_METHOD(UnderAPushedClock_ScalesThatClock)
	{
		UE::UAF::FUAFAnimNodeReferenceCollector GCReferences;
		UE::UAF::FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, FrameDelta);

		Context.PushPlayRate(2.0f);
		Context.PushDeltaTime(0.5f);
		const FRigUnit_UAFGetScaledDeltaTime Unit = ExecuteGetScaledDeltaTime();
		Context.PopDeltaTime();
		Context.PopPlayRate();

		ASSERT_THAT(IsTrue(Unit.bValid));
		ASSERT_THAT(IsNear(Unit.ScaledDeltaTime, 1.0f, UE_KINDA_SMALL_NUMBER));
	}

	TEST_METHOD(OutsideUpdate_ReturnsZeroAndInvalid)
	{
		const FRigUnit_UAFGetScaledDeltaTime Unit = ExecuteGetScaledDeltaTime();
		ASSERT_THAT(IsFalse(Unit.bValid));
		ASSERT_THAT(IsNear(Unit.ScaledDeltaTime, 0.0f, UE_KINDA_SMALL_NUMBER));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
