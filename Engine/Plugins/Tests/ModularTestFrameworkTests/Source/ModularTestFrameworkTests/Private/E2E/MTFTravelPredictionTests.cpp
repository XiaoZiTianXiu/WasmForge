// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFTravelPredictionTests.h"

#include "E2E/MTFTravelPrediction.h"
#include "ModularTestSuite.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFTravelPredictionTests)

void UMTFTravelPrediction_ParseServerMapURL::RunTest_Implementation(UModularTestSuite* Suite)
{
	FString MapName;
	FString GameModePath;

	UE::MTF::E2E::ParseServerMapURL(TEXT("/Engine/Maps/Entry?listen?Game=/Script/Engine.GameModeBase?NoSeamlessTravel"), MapName, GameModePath);
	TEST_ASSERT_EQUAL_STRING(TEXT("full URL map"), *MapName, TEXT("Entry"));
	TEST_ASSERT_EQUAL_STRING(TEXT("full URL gamemode"), *GameModePath, TEXT("/Script/Engine.GameModeBase"));

	UE::MTF::E2E::ParseServerMapURL(TEXT("/Game/Test/Maps/TestMap_Empty?listen"), MapName, GameModePath);
	TEST_ASSERT_EQUAL_STRING(TEXT("no Game key map"), *MapName, TEXT("TestMap_Empty"));
	TEST_ASSERT_TRUE(TEXT("no Game key leaves gamemode empty"), GameModePath.IsEmpty());

	UE::MTF::E2E::ParseServerMapURL(TEXT("/Engine/Maps/Entry"), MapName, GameModePath);
	TEST_ASSERT_EQUAL_STRING(TEXT("bare map"), *MapName, TEXT("Entry"));
	TEST_ASSERT_TRUE(TEXT("bare map leaves gamemode empty"), GameModePath.IsEmpty());

	UE::MTF::E2E::ParseServerMapURL(TEXT("/Engine/Maps/Entry?game=/Script/Engine.GameModeBase"), MapName, GameModePath);
	TEST_ASSERT_EQUAL_STRING(TEXT("case-insensitive Game key"), *GameModePath, TEXT("/Script/Engine.GameModeBase"));

	UE::MTF::E2E::ParseServerMapURL(TEXT("/Engine/Maps/Entry?Game="), MapName, GameModePath);
	TEST_ASSERT_TRUE(TEXT("empty Game value leaves gamemode empty"), GameModePath.IsEmpty());
}

void UMTFTravelPrediction_DecisionTable::RunTest_Implementation(UModularTestSuite* Suite)
{
	const FString MatchURL = TEXT("/Engine/Maps/Entry?listen?Game=/Script/Engine.GameModeBase");

	UE::MTF::E2E::FMTFServerTravelPredictionInputs SettledMatch;
	SettledMatch.bHasWireSession = true;
	SettledMatch.bSessionEmptied = false;
	SettledMatch.SecondsSinceAdvertisement = 0.5;
	SettledMatch.bSettled = true;
	SettledMatch.bHasCurrentWorld = true;
	SettledMatch.CurrentMapName = TEXT("Entry");
	SettledMatch.CurrentGameModePath = TEXT("/Script/Engine.GameModeBase");

	TEST_ASSERT_FALSE(TEXT("settled fresh same-map match skips travel"), UE::MTF::E2E::WillServerTravelForConfigure(SettledMatch, MatchURL));
	TEST_ASSERT_FALSE(TEXT("empty URL never travels"), UE::MTF::E2E::WillServerTravelForConfigure(UE::MTF::E2E::FMTFServerTravelPredictionInputs(), FString()));
	TEST_ASSERT_TRUE(TEXT("default unknown inputs travel"), UE::MTF::E2E::WillServerTravelForConfigure(UE::MTF::E2E::FMTFServerTravelPredictionInputs(), MatchURL));

	UE::MTF::E2E::FMTFServerTravelPredictionInputs NoSession = SettledMatch;
	NoSession.bHasWireSession = false;
	TEST_ASSERT_TRUE(TEXT("missing wire session travels"), UE::MTF::E2E::WillServerTravelForConfigure(NoSession, MatchURL));

	UE::MTF::E2E::FMTFServerTravelPredictionInputs Emptied = SettledMatch;
	Emptied.bSessionEmptied = true;
	TEST_ASSERT_TRUE(TEXT("emptied session travels"), UE::MTF::E2E::WillServerTravelForConfigure(Emptied, MatchURL));

	UE::MTF::E2E::FMTFServerTravelPredictionInputs Stale = SettledMatch;
	Stale.SecondsSinceAdvertisement = 5.0;
	TEST_ASSERT_TRUE(TEXT("stale advertisement travels"), UE::MTF::E2E::WillServerTravelForConfigure(Stale, MatchURL));

	UE::MTF::E2E::FMTFServerTravelPredictionInputs Unsettled = SettledMatch;
	Unsettled.bSettled = false;
	TEST_ASSERT_TRUE(TEXT("unsettled world travels"), UE::MTF::E2E::WillServerTravelForConfigure(Unsettled, MatchURL));

	UE::MTF::E2E::FMTFServerTravelPredictionInputs NoWorld = SettledMatch;
	NoWorld.bHasCurrentWorld = false;
	TEST_ASSERT_TRUE(TEXT("unknown world travels"), UE::MTF::E2E::WillServerTravelForConfigure(NoWorld, MatchURL));

	UE::MTF::E2E::FMTFServerTravelPredictionInputs MapMismatch = SettledMatch;
	MapMismatch.CurrentMapName = TEXT("TestMap_Empty");
	TEST_ASSERT_TRUE(TEXT("map mismatch travels"), UE::MTF::E2E::WillServerTravelForConfigure(MapMismatch, MatchURL));

	UE::MTF::E2E::FMTFServerTravelPredictionInputs GameModeMismatch = SettledMatch;
	GameModeMismatch.CurrentGameModePath = TEXT("/Game/Test/GameModes/TestGameMode.TestGameMode_C");
	TEST_ASSERT_TRUE(TEXT("gamemode mismatch travels"), UE::MTF::E2E::WillServerTravelForConfigure(GameModeMismatch, MatchURL));

	UE::MTF::E2E::FMTFServerTravelPredictionInputs CaseInsensitive = SettledMatch;
	CaseInsensitive.CurrentMapName = TEXT("entry");
	CaseInsensitive.CurrentGameModePath = TEXT("/script/engine.gamemodebase");
	TEST_ASSERT_FALSE(TEXT("case-insensitive match skips travel"), UE::MTF::E2E::WillServerTravelForConfigure(CaseInsensitive, MatchURL));

	UE::MTF::E2E::FMTFServerTravelPredictionInputs Recycled = SettledMatch;
	Recycled.bRecycleSessionInPlace = true;
	TEST_ASSERT_TRUE(TEXT("recycled claim travels even on settled same-map match"), UE::MTF::E2E::WillServerTravelForConfigure(Recycled, MatchURL));
	TEST_ASSERT_FALSE(TEXT("recycled claim with empty URL never travels"), UE::MTF::E2E::WillServerTravelForConfigure(Recycled, FString()));
}
