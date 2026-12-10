// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_TESTS && WITH_EDITOR

#include "Cooker/CookRand.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetNodeHelperLibrary.h"
#include "Math/RandomStream.h"
#include "Tests/TestHarnessAdapter.h"

namespace UE::Kismet::Test
{
	// Draws a sequence from the Kismet RNG nodes that construction scripts bake into cooked packages, under a cook
	// scope seeded exactly as AActor::ProcessUserConstructionScript seeds it. Two calls with the same seed must agree.
	static TArray<int32> DrawUnderCookScope(int32 Seed)
	{
		UE::Cook::FCookRandScope Scope(Seed, UE::Cook::ECookRandScope::Overwrite);

		TArray<int32> Draws;
		for (int32 Index = 0; Index < 16; ++Index)
		{
			Draws.Add(UKismetMathLibrary::RandomInteger(1000000));
			Draws.Add(UKismetMathLibrary::RandomIntegerInRange(0, 1000000));
			Draws.Add(static_cast<int32>(UKismetMathLibrary::RandomInteger64(1000000000000) % 1000000));
			Draws.Add(static_cast<int32>(UKismetMathLibrary::RandomInteger64InRange(0, 1000000)));
			Draws.Add(UKismetMathLibrary::RandomBool() ? 1 : 0);
			Draws.Add(UKismetMathLibrary::RandomBoolWithWeight(0.5f) ? 1 : 0);
			Draws.Add(static_cast<int32>(UKismetMathLibrary::RandomFloat() * 1000000.0));
			Draws.Add(static_cast<int32>(UKismetMathLibrary::RandomFloatInRange(0.0, 1.0) * 1000000.0));

			const FVector UnitVector = UKismetMathLibrary::RandomUnitVector();
			Draws.Add(static_cast<int32>(UnitVector.X * 100000.0));
			Draws.Add(static_cast<int32>(UnitVector.Y * 100000.0));

			const FVector ConeVector = UKismetMathLibrary::RandomUnitVectorInConeInRadians(FVector::UpVector, 0.5f);
			Draws.Add(static_cast<int32>(ConeVector.X * 100000.0));

			const FVector EllipticalConeVector = UKismetMathLibrary::RandomUnitVectorInEllipticalConeInRadians(FVector::UpVector, 0.5f, 0.25f);
			Draws.Add(static_cast<int32>(EllipticalConeVector.X * 100000.0));

			const FVector BoxPoint = UKismetMathLibrary::RandomPointInBoundingBox(FVector::ZeroVector, FVector(100.0));
			Draws.Add(static_cast<int32>(BoxPoint.X * 1000.0));

			const FRotator Rotator = UKismetMathLibrary::RandomRotator(true);
			Draws.Add(static_cast<int32>(Rotator.Yaw * 1000.0f));

			// StartIdx = INDEX_NONE forces the random-bit path; a valid StartIdx would return without drawing.
			Draws.Add(UKismetNodeHelperLibrary::GetRandomUnmarkedBit(0, INDEX_NONE, 16));

			FRandomStream SeededStream;
			UKismetMathLibrary::SeedRandomStream(SeededStream);
			Draws.Add(SeededStream.GetInitialSeed());

			FLinearColor HueColor;
			UKismetMathLibrary::LinearColor_SetRandomHue(HueColor);
			Draws.Add(static_cast<int32>(HueColor.R * 100000.0f));
		}
		return Draws;
	}

	// Repro for construction-script RNG cook non-determinism: identically seeded cook scopes must produce identical
	// draws from the Kismet RNG nodes. Before these nodes consulted FCookRand this failed, because they drew from the
	// process-global FMath stream, so two scopes drew consecutive (unequal) values regardless of the seed.
	TEST_CASE_NAMED(
		KismetCookRand_ConstructionScriptDeterminism,
		"UE::Kismet::CookRand::ConstructionScriptDeterminism",
		"[Kismet][CookDeterminism][EditorContext][EngineFilter]")
	{
		const int32 Seed = UE::Cook::FCookRand::ConstructSeed(TEXT("/Game/Repro/BP_Shrine.BP_Shrine_C"));

		const TArray<int32> First = DrawUnderCookScope(Seed);
		const TArray<int32> Second = DrawUnderCookScope(Seed);
		REQUIRE_MESSAGE(TEXT("Equal seeds must reproduce the same Kismet RNG draws"), First == Second);

		// A different actor path yields a different seed and different draws, proving the scope is actually consulted
		// rather than a constant being returned.
		const int32 OtherSeed = UE::Cook::FCookRand::ConstructSeed(TEXT("/Game/Repro/BP_Shrine.BP_Shrine_Other_C"));
		const TArray<int32> Other = DrawUnderCookScope(OtherSeed);
		REQUIRE_MESSAGE(TEXT("Different seeds must produce different Kismet RNG draws"), First != Other);
	}

	// The accessor returns null outside a cook scope, so the nodes take their original FMath branch rather than the cook
	// stream; the range check confirms that branch still returns a valid value.
	TEST_CASE_NAMED(
		KismetCookRand_NoScopeUsesFMath,
		"UE::Kismet::CookRand::NoScopeUsesFMath",
		"[Kismet][CookDeterminism][EditorContext][EngineFilter]")
	{
		REQUIRE(UE::Cook::GetThreadScopeRandomStream() == nullptr);

		const int32 Value = UKismetMathLibrary::RandomIntegerInRange(0, 10);
		REQUIRE((Value >= 0 && Value <= 10));
	}
}

#endif // WITH_TESTS && WITH_EDITOR
