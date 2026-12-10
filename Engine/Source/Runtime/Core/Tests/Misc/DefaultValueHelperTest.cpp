// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "CoreMinimal.h"
#include "Math/Color.h"
#include "Misc/DefaultValueHelper.h"

#include "Tests/TestHarnessAdapter.h"

#include <catch2/catch_approx.hpp>

TEST_CASE("System::Core::Misc::DefaultValueHelper::ParseColor", "[Core][Misc][DefaultValueHelper]")
{
	SECTION("Parse 3 int elements and default the missing alpha element to 255")
	{
		FColor Result;
		CHECK(FDefaultValueHelper::ParseColor(TEXT("255,128,64"), Result));
		CHECK(Result == FColor(255, 128, 64, 255));
	}

	SECTION("Parse 4 int elements")
	{
		FColor Result;
		CHECK(FDefaultValueHelper::ParseColor(TEXT("255,128,64,32"), Result));
		CHECK(Result == FColor(255, 128, 64, 32));
	}

	SECTION("Parse R=,G=,B= elements and default the missing alpha element to 255")
	{
		FColor Result;
		CHECK(FDefaultValueHelper::ParseColor(TEXT("R=255,G=128,B=64"), Result));
		CHECK(Result == FColor(255, 128, 64, 255));
	}

	SECTION("Parse R=,G=,B=,A= elements in order")
	{
		FColor Result;
		CHECK(FDefaultValueHelper::ParseColor(TEXT("R=255,G=128,B=64,A=32"), Result));
		CHECK(Result == FColor(255, 128, 64, 32));
	}

	SECTION("Parse R=,G=,B= elements out of order and default the missing alpha element to 255")
	{
		FColor Result;
		CHECK(FDefaultValueHelper::ParseColor(TEXT("B=64,G=128,R=255"), Result));
		CHECK(Result == FColor(255, 128, 64, 255));
	}

	SECTION("Parse R=,G=,B= elements out of order with Alpha at the end")
	{
		FColor Result;
		CHECK(FDefaultValueHelper::ParseColor(TEXT("B=64,G=128,R=255,A=32"), Result));
		CHECK(Result == FColor(255, 128, 64, 32));
	}

	SECTION("Parse R=,G=,B=,A= elements out of order")
	{
		FColor Result;
		CHECK(FDefaultValueHelper::ParseColor(TEXT("B=64,G=128,A=32,R=255"), Result));
		CHECK(Result == FColor(255, 128, 64, 32));
	}

	SECTION("Empty string rejected")
	{
		FColor Result;
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT(""), Result));
	}

	SECTION("Empty elements rejected")
	{
		FColor Result;
		// 3-tuple — each position individually empty
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT(",128,64"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("255,,64"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("255,128,"), Result));
		// 4-tuple — each position individually empty
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT(",128,64,32"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("255,,64,32"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("255,128,,32"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("255,128,64,"), Result));
		// All elements empty
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT(",,"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT(",,,"), Result));
	}

	SECTION("Non-numeric string elements rejected")
	{
		FColor Result;
		// 3-tuple — each position individually non-numeric
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("foo,128,64"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("255,foo,64"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("255,128,foo"), Result));
		// 4-tuple — each position individually non-numeric
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("foo,128,64,32"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("255,foo,64,32"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("255,128,foo,32"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("255,128,64,foo"), Result));
		// All elements non-numeric
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("foo,bar,baz"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("foo,bar,baz,qux"), Result));
	}

	SECTION("Float values rejected")
	{
		FColor Result;
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("1.5,2.5,3.5"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("1.5,2.5,3.5,4.5"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("255,128,64,1.5"), Result));
	}

	SECTION("Missing R=, G=, or B= named element rejected")
	{
		FColor Result;
		// One of R/G/B replaced by A= in the 3-element form
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("G=128,B=64,A=32"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("R=255,B=64,A=32"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("R=255,G=128,A=32"), Result));
		// Only two named elements present (too few commas — caught before fallback)
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("R=255,G=128"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("R=255,B=64"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseColor(TEXT("G=128,B=64"), Result));
	}
}

TEST_CASE("System::Core::Misc::DefaultValueHelper::ParseLinearColor", "[Core][Misc][DefaultValueHelper]")
{
	SECTION("Parse 3 float elements and default the missing alpha element to 1.0")
	{
		FLinearColor Result(ForceInitToZero);
		CHECK(FDefaultValueHelper::ParseLinearColor(TEXT("1.0,0.5,0.25"), Result));
		CHECK(Result.R == Catch::Approx(1.0f));
		CHECK(Result.G == Catch::Approx(0.5f));
		CHECK(Result.B == Catch::Approx(0.25f));
		CHECK(Result.A == Catch::Approx(1.0f));
	}

	SECTION("Parse 4 float elements")
	{
		FLinearColor Result(ForceInitToZero);
		CHECK(FDefaultValueHelper::ParseLinearColor(TEXT("1.0,0.5,0.25,0.75"), Result));
		CHECK(Result.R == Catch::Approx(1.0f));
		CHECK(Result.G == Catch::Approx(0.5f));
		CHECK(Result.B == Catch::Approx(0.25f));
		CHECK(Result.A == Catch::Approx(0.75f));
	}

	SECTION("Parse R=,G=,B= elements and default the missing alpha element to 1.0")
	{
		FLinearColor Result(ForceInitToZero);
		CHECK(FDefaultValueHelper::ParseLinearColor(TEXT("R=1.0,G=0.5,B=0.25"), Result));
		CHECK(Result.R == Catch::Approx(1.0f));
		CHECK(Result.G == Catch::Approx(0.5f));
		CHECK(Result.B == Catch::Approx(0.25f));
		CHECK(Result.A == Catch::Approx(1.0f));
	}

	SECTION("Parse R=,G=,B=,A= elements in order")
	{
		FLinearColor Result(ForceInitToZero);
		CHECK(FDefaultValueHelper::ParseLinearColor(TEXT("R=1.0,G=0.5,B=0.25,A=0.75"), Result));
		CHECK(Result.R == Catch::Approx(1.0f));
		CHECK(Result.G == Catch::Approx(0.5f));
		CHECK(Result.B == Catch::Approx(0.25f));
		CHECK(Result.A == Catch::Approx(0.75f));
	}

	SECTION("Parse R=,G=,B= elements out of order and default the missing alpha element to 1.0")
	{
		FLinearColor Result(ForceInitToZero);
		CHECK(FDefaultValueHelper::ParseLinearColor(TEXT("B=0.25,G=0.5,R=1.0"), Result));
		CHECK(Result.R == Catch::Approx(1.0f));
		CHECK(Result.G == Catch::Approx(0.5f));
		CHECK(Result.B == Catch::Approx(0.25f));
		CHECK(Result.A == Catch::Approx(1.0f));
	}

	SECTION("Parse R=,G=,B= elements out of order with Alpha at the end")
	{
		FLinearColor Result(ForceInitToZero);
		CHECK(FDefaultValueHelper::ParseLinearColor(TEXT("B=0.25,G=0.5,R=1.0,A=0.75"), Result));
		CHECK(Result.R == Catch::Approx(1.0f));
		CHECK(Result.G == Catch::Approx(0.5f));
		CHECK(Result.B == Catch::Approx(0.25f));
		CHECK(Result.A == Catch::Approx(0.75f));
	}

	SECTION("Parse R=,G=,B=,A= elements out of order")
	{
		FLinearColor Result(ForceInitToZero);
		CHECK(FDefaultValueHelper::ParseLinearColor(TEXT("B=0.25,G=0.5,A=0.75,R=1.0"), Result));
		CHECK(Result.R == Catch::Approx(1.0f));
		CHECK(Result.G == Catch::Approx(0.5f));
		CHECK(Result.B == Catch::Approx(0.25f));
		CHECK(Result.A == Catch::Approx(0.75f));
	}

	SECTION("Missing R=, G=, or B= named element rejected")
	{
		FLinearColor Result(ForceInitToZero);
		// One of R/G/B replaced by A= in the 3-element form
		CHECK_FALSE(FDefaultValueHelper::ParseLinearColor(TEXT("G=0.5,B=0.25,A=0.75"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseLinearColor(TEXT("R=1.0,B=0.25,A=0.75"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseLinearColor(TEXT("R=1.0,G=0.5,A=0.75"), Result));
		// Only two named elements present (too few commas — caught before fallback)
		CHECK_FALSE(FDefaultValueHelper::ParseLinearColor(TEXT("R=1.0,G=0.5"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseLinearColor(TEXT("R=1.0,B=0.25"), Result));
		CHECK_FALSE(FDefaultValueHelper::ParseLinearColor(TEXT("G=0.5,B=0.25"), Result));
	}
}

#endif // WITH_LOW_LEVEL_TESTS
