// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "TestDriver.h"
#include "TestHarness.h"

#include "Interfaces/OnlineSessionInterface.h"
#include "OnlineSubsystem.h"

struct FSessionIsPlayerInSessionStep : public FTestPipeline::FStep
{
	FSessionIsPlayerInSessionStep(FName InSessionName, FUniqueNetIdPtr* InPlayer)
		: TestSessionName(InSessionName)
		, Player(InPlayer)
	{}

	virtual ~FSessionIsPlayerInSessionStep() = default;

	virtual EContinuance Tick(IOnlineSubsystem* OnlineSubsystem) override
	{
		OnlineSessionPtr = OnlineSubsystem->GetSessionInterface();
		REQUIRE(OnlineSessionPtr != nullptr);

		bIsPlayerInSession = OnlineSessionPtr->IsPlayerInSession(TestSessionName, *Player->Get());
		CHECK(bIsPlayerInSession);

		return EContinuance::Done;
	}

protected:
	FName TestSessionName = {};
	FUniqueNetIdPtr* Player = nullptr;
	bool bIsPlayerInSession = false;
	IOnlineSessionPtr OnlineSessionPtr = nullptr;
};