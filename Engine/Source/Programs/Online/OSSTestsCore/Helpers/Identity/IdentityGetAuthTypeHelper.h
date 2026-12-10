// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "TestDriver.h"
#include "TestHarness.h"

#include "Interfaces/OnlineIdentityInterface.h"
#include "OnlineSubsystem.h"

struct FIdentityGetAuthTypeStep : public FTestPipeline::FStep
{
	FIdentityGetAuthTypeStep(TFunction<void(FString)>&& InStateSaver)
		: StateSaver(MoveTemp(InStateSaver))
	{}

	FIdentityGetAuthTypeStep()
		: StateSaver([](FString) {})
	{}

	virtual ~FIdentityGetAuthTypeStep() = default;

	virtual EContinuance Tick(IOnlineSubsystem* OnlineSubsystem) override
	{
		IOnlineIdentityPtr OnlineIdentityPtr = OnlineSubsystem->GetIdentityInterface();

		AuthType = OnlineIdentityPtr->GetAuthType();
		if (OnlineSubsystem->GetSubsystemName() == NULL_SUBSYSTEM)
		{
			CHECK(AuthType.IsEmpty());
		}
		else
		{
			CHECK(!AuthType.IsEmpty());
		}

		StateSaver(AuthType);

		return EContinuance::Done;
	}

protected:
	FString AuthType = FString(TEXT(""));
	TFunction<void(FString)> StateSaver;
};