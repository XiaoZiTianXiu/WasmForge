// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Curves/KeyHandle.h"
#include "Curves/RichCurve.h"
#include "Curves/SimpleCurve.h"
#include "Misc/AutomationTest.h"
#include "UObject/Class.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::Curves::Tests
{
	/** Whether the struct is identical to another, as comparing a property of the type would find */
	template<typename StructType>
	bool IsIdentical(const StructType& A, const StructType& B)
	{
		return StructType::StaticStruct()->CompareScriptStruct(&A, &B, PPF_None);
	}
}

// Key handles are made for one curve and aren't copied, so they aren't part of what makes two curves the same
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCurveIdentityTest, "System.Engine.Curves.Identity", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FCurveIdentityTest::RunTest(const FString& Parameters)
{
	using namespace UE::Curves::Tests;

	// Adding keys allocates their handles, which are never the same for two curves
	FRichCurve RichA;
	RichA.AddKey(0.f, 0.f);
	RichA.AddKey(1.f, 1.f);
	FRichCurve RichB;
	RichB.AddKey(0.f, 0.f);
	RichB.AddKey(1.f, 1.f);

	// A copy made through reflection doesn't carry the handles
	FRichCurve RichCopy;
	FRichCurve::StaticStruct()->CopyScriptStruct(&RichCopy, &RichA);
	TestEqual(TEXT("The reflected copy of a rich curve has its keys"), RichCopy.GetNumKeys(), 2);
	TestTrue(TEXT("A rich curve with handles is identical to a reflected copy of itself"), IsIdentical(RichA, RichCopy));
	TestTrue(TEXT("Rich curves built separately with equal keys are identical"), IsIdentical(RichA, RichB));

	RichCopy.Keys[1].Value = 5.f;
	TestFalse(TEXT("Rich curves with a different key value are not identical"), IsIdentical(RichA, RichCopy));
	RichB.AddKey(2.f, 2.f);
	TestFalse(TEXT("Rich curves with different keys are not identical"), IsIdentical(RichA, RichB));

	FSimpleCurve SimpleA;
	SimpleA.AddKey(0.f, 0.f);
	SimpleA.AddKey(1.f, 1.f);
	FSimpleCurve SimpleB;
	SimpleB.AddKey(0.f, 0.f);
	SimpleB.AddKey(1.f, 1.f);

	FSimpleCurve SimpleCopy;
	FSimpleCurve::StaticStruct()->CopyScriptStruct(&SimpleCopy, &SimpleA);
	TestEqual(TEXT("The reflected copy of a simple curve has its keys"), SimpleCopy.GetNumKeys(), 2);
	TestTrue(TEXT("A simple curve with handles is identical to a reflected copy of itself"), IsIdentical(SimpleA, SimpleCopy));
	TestTrue(TEXT("Simple curves built separately with equal keys are identical"), IsIdentical(SimpleA, SimpleB));

	SimpleCopy.Keys[1].Value = 5.f;
	TestFalse(TEXT("Simple curves with a different key value are not identical"), IsIdentical(SimpleA, SimpleCopy));
	SimpleB.AddKey(2.f, 2.f);
	TestFalse(TEXT("Simple curves with different keys are not identical"), IsIdentical(SimpleA, SimpleB));

	// A lookup table has no reflected state, so its handles never made a difference
	FKeyHandleLookupTable TableWithHandles;
	TableWithHandles.AllocateHandle(0);
	TableWithHandles.AllocateHandle(1);
	FKeyHandleLookupTable EmptyTable;
	TestTrue(TEXT("A lookup table with handles is identical to an empty one"), IsIdentical(TableWithHandles, EmptyTable));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
