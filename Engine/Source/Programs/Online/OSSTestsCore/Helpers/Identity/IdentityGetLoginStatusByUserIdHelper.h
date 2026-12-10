// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "TestDriver.h"
#include "TestHarness.h"

#include "Interfaces/OnlineIdentityInterface.h"
#include "OnlineSubsystem.h"

struct FIdentityGetLoginStatusByUserIdStep : public FTestPipeline::FStep
{
	FIdentityGetLoginStatusByUserIdStep(FUniqueNetIdPtr* InUserId, ELoginStatus::Type InExpectedStatus)
		: UserId(InUserId)
		, ExpectedStatus(InExpectedStatus)
	{}

	virtual ~FIdentityGetLoginStatusByUserIdStep() = default;

	virtual EContinuance Tick(IOnlineSubsystem* OnlineSubsystem) override
	{
		IOnlineIdentityPtr OnlineIdentityPtr = OnlineSubsystem->GetIdentityInterface();

		REQUIRE(UserId->IsValid());
		
		LoginStatusType = OnlineIdentityPtr->GetLoginStatus(*UserId->Get());
		CHECK(LoginStatusType == ExpectedStatus);

		return EContinuance::Done;
	}

protected:
	FUniqueNetIdPtr* UserId = nullptr;
	ELoginStatus::Type LoginStatusType = ELoginStatus::Type::NotLoggedIn;
	ELoginStatus::Type ExpectedStatus = ELoginStatus::Type::NotLoggedIn;
};