// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslCommentHeader.h"
#include "GraphDsl/DslNumberText.h"
#include "Tests/GraphDslTestFixture.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslNumberTextSpec, "GraphDsl.Core.NumberText", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslNumberTextSpec)

void FGraphDslNumberTextSpec::Define()
{
	Describe(TEXT("CanonicalFloatText"), [this]()
	{
		It(TEXT("renders the shortest decimal that round-trips the float"), [this]()
		{
			// double(0.15f) is 0.15000000596046448; the float-shortest rendering stays readable.
			TestEqualSensitive(TEXT("0.15f"), CanonicalFloatText(0.15f), FString(TEXT("0.15")));
			TestEqualSensitive(TEXT("0.5f"), CanonicalFloatText(0.5f), FString(TEXT("0.5")));
			TestEqualSensitive(TEXT("-2.5f"), CanonicalFloatText(-2.5f), FString(TEXT("-2.5")));
			TestEqualSensitive(TEXT("0"), CanonicalFloatText(0.0f), FString(TEXT("0")));
			// 1/3 as a float32 needs 8 significant digits to round-trip.
			TestEqualSensitive(TEXT("1/3"), CanonicalFloatText(1.0f / 3.0f), FString(TEXT("0.33333334")));
		});

		It(TEXT("renders integral floats in plain decimal"), [this]()
		{
			TestEqualSensitive(TEXT("1"), CanonicalFloatText(1.0f), FString(TEXT("1")));
			TestEqualSensitive(TEXT("100"), CanonicalFloatText(100.0f), FString(TEXT("100")));
			TestEqualSensitive(TEXT("1e+20"), CanonicalFloatText(1.0e20f), FString(TEXT("1e+20")));
		});

		It(TEXT("round-trips a sweep of odd values bit-exactly"), [this]()
		{
			const float Values[] = { 0.1f, 3.14159265f, 1.0e-8f, 1.0e20f, -0.0001f, 123456.78f };
			for (const float Value : Values)
			{
				// Strict == (TestEqual's float overload applies a tolerance).
				TestTrue(FString::Printf(TEXT("'%s' parses back bit-exactly"), *CanonicalFloatText(Value)),
					FCString::Atof(*CanonicalFloatText(Value)) == Value);
			}
		});

		It(TEXT("renders non-finite values as text no strict parser accepts"), [this]()
		{
			// Non-finite output must parse as label text, not a tag number.
			float Parsed = 0.0f;
			TestFalse(TEXT("inf rejected"), ParseStrictTagNumber(CanonicalFloatText(std::numeric_limits<float>::infinity()), Parsed));
			TestFalse(TEXT("nan rejected"), ParseStrictTagNumber(CanonicalFloatText(std::numeric_limits<float>::quiet_NaN()), Parsed));
			TestEqualSensitive(TEXT("nan"), CanonicalFloatText(-std::numeric_limits<float>::quiet_NaN()), FString(TEXT("nan")));
			TestEqualSensitive(TEXT("-inf"), CanonicalFloatText(-std::numeric_limits<float>::infinity()), FString(TEXT("-inf")));
			TestTrue(TEXT("CanonicalFloat keeps infinity"), CanonicalFloat(std::numeric_limits<float>::infinity()) == std::numeric_limits<double>::infinity());
		});

		It(TEXT("expands a large float from its shortest decimal"), [this]()
		{
			TestEqualSensitive(TEXT("3e15f"), CanonicalFloatText(3.0e15f), FString(TEXT("3000000000000000")));
		});
	});

	Describe(TEXT("CanonicalDoubleText"), [this]()
	{
		It(TEXT("renders the shortest decimal that stays a Float on reparse"), [this]()
		{
			TestEqualSensitive(TEXT("1.0"), CanonicalDoubleText(1.0), FString(TEXT("1.0")));
			TestEqualSensitive(TEXT("2.5"), CanonicalDoubleText(2.5), FString(TEXT("2.5")));
			TestEqualSensitive(TEXT("-0.0"), CanonicalDoubleText(-0.0), FString(TEXT("-0.0")));
			TestEqualSensitive(TEXT("30.0"), CanonicalDoubleText(30.0), FString(TEXT("30.0")));
			TestEqualSensitive(TEXT("360.0"), CanonicalDoubleText(360.0), FString(TEXT("360.0")));
			TestEqualSensitive(TEXT("1234.5"), CanonicalDoubleText(1234.5), FString(TEXT("1234.5")));
			// Exponent form only past the repr thresholds: below 1e-4 and from 1e16 up.
			TestEqualSensitive(TEXT("0.0001"), CanonicalDoubleText(0.0001), FString(TEXT("0.0001")));
			TestEqualSensitive(TEXT("1e-05"), CanonicalDoubleText(0.00001), FString(TEXT("1e-05")));
			TestEqualSensitive(TEXT("1e+16"), CanonicalDoubleText(1.0e16), FString(TEXT("1e+16")));
			TestEqualSensitive(TEXT("nan"), CanonicalDoubleText(std::numeric_limits<double>::quiet_NaN()), FString(TEXT("nan")));
			TestEqualSensitive(TEXT("-inf"), CanonicalDoubleText(-std::numeric_limits<double>::infinity()), FString(TEXT("-inf")));
		});

		It(TEXT("round-trips a sweep of odd doubles bit-exactly"), [this]()
		{
			const double Values[] = { 0.1, 3.141592653589793, 1.0e-300, 1.0e300, -0.0001, 123456.789 };
			for (const double Value : Values)
			{
				// Strict == (TestEqual's double overload applies a tolerance).
				TestTrue(FString::Printf(TEXT("'%s' parses back bit-exactly"), *CanonicalDoubleText(Value)),
					FCString::Atod(*CanonicalDoubleText(Value)) == Value);
			}
		});
	});

	Describe(TEXT("CanonicalFloat"), [this]()
	{
		It(TEXT("carries the double whose rendering matches the text"), [this]()
		{
			// The stored double must match the emitted decimal exactly, without float noise.
			TestTrue(TEXT("0.15f as double"), CanonicalFloat(0.15f) == 0.15);
			TestTrue(TEXT("0.5f as double"), CanonicalFloat(0.5f) == 0.5);
			TestTrue(TEXT("text agreement"), CanonicalFloat(3.14159265f) == FCString::Atod(*CanonicalFloatText(3.14159265f)));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
