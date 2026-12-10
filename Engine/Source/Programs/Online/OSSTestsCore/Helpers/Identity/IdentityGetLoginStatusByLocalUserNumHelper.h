// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "TestDriver.h"
#include "TestHarness.h"

#include "Interfaces/OnlineIdentityInterface.h"
#include "OnlineSubsystem.h"

struct FIdentityGetLoginStatusByLocalUserNumStep : public FTestPipeline::FStep
{
	FIdentityGetLoginStatusByLocalUserNumStep(int32 InLocalUserNum, ELoginStatus::Type InExpectedStatusType)
		: LocalUserNum(InLocalUserNum)
		, ExpectedStatusType(InExpectedStatusType)
	{}

	virtual ~FIdentityGetLoginStatusByLocalUserNumStep() = default;

	virtual EContinuance Tick(IOnlineSubsystem* OnlineSubsystem) override
	{
		IOnlineIdentityPtr OnlineIdentityPtr = OnlineSubsystem->GetIdentityInterface();

		LoginStatusType = OnlineIdentityPtr->GetLoginStatus(LocalUserNum);
		CHECK(LoginStatusType == ExpectedStatusType);

		return EContinuance::Done;
	}

protected:
	int32 LocalUserNum = 0;
	ELoginStatus::Type LoginStatusType = ELoginStatus::Type::NotLoggedIn;
	ELoginStatus::Type ExpectedStatusType = ELoginStatus::Type::NotLoggedIn;
};