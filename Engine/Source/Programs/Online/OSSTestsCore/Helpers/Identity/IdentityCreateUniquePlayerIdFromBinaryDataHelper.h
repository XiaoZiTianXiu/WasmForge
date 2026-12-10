// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "TestDriver.h"
#include "TestHarness.h"

#include "Interfaces/OnlineIdentityInterface.h"
#include "OnlineSubsystem.h"

struct FIdentityCreateUniquePlayerIdFromBinaryDataStep : public FTestPipeline::FStep
{
	FIdentityCreateUniquePlayerIdFromBinaryDataStep(uint8* InBytes, int32 InSize, TFunction<void(FUniqueNetIdPtr)>&& InStateSaver)
		: Bytes(InBytes)
		, Size(InSize)
		, StateSaver(MoveTemp(InStateSaver))
	{}

	FIdentityCreateUniquePlayerIdFromBinaryDataStep(uint8* InBytes, int32 InSize)
		: Bytes(InBytes)
		, Size(InSize)
		, StateSaver([](FUniqueNetIdPtr) {})
	{}

	virtual ~FIdentityCreateUniquePlayerIdFromBinaryDataStep() = default;

	virtual EContinuance Tick(IOnlineSubsystem* OnlineSubsystem) override
	{
		IOnlineIdentityPtr OnlineIdentityPtr = OnlineSubsystem->GetIdentityInterface();

		UniqueNetId = OnlineIdentityPtr->CreateUniquePlayerId(Bytes, Size);
		REQUIRE(UniqueNetId.IsValid());

		CHECK(UniqueNetId->ToString().Len() > 0);
	
		StateSaver(UniqueNetId);

		return EContinuance::Done;
	}

protected:
	uint8* Bytes = nullptr;
	int32 Size = 0;
	FUniqueNetIdPtr UniqueNetId = nullptr;
	TFunction<void(FUniqueNetIdPtr)> StateSaver;
};