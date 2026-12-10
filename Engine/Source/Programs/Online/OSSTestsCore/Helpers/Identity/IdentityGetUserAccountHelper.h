// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "TestDriver.h"
#include "TestHarness.h"

#include "Interfaces/OnlineIdentityInterface.h"
#include "OnlineSubsystem.h"

struct FIdentityGetUserAccountStep : public FTestPipeline::FStep
{
	FIdentityGetUserAccountStep(FUniqueNetIdPtr* InUniqueNetId, TFunction<void(TSharedPtr<FUserOnlineAccount>)>&& InStateSaver)
		: UniqueNetId(InUniqueNetId)
		, StateSaver(MoveTemp(InStateSaver))
	{}

	FIdentityGetUserAccountStep(FUniqueNetIdPtr* InUniqueNetId)
		: UniqueNetId(InUniqueNetId)
		, StateSaver([](TSharedPtr<FUserOnlineAccount>) {})
	{}

	virtual ~FIdentityGetUserAccountStep() = default;

	virtual EContinuance Tick(IOnlineSubsystem* OnlineSubsystem) override
	{
		IOnlineIdentityPtr OnlineIdentityPtr = OnlineSubsystem->GetIdentityInterface();

		REQUIRE(UniqueNetId != nullptr);

		UserAccount = OnlineIdentityPtr->GetUserAccount(*UniqueNetId->Get());
		REQUIRE(UserAccount != nullptr);
		CHECK(UserAccount->GetUserId()->ToString() == *UniqueNetId->Get()->ToString());

		StateSaver(UserAccount);

		return EContinuance::Done;
	}

protected:
	TSharedPtr<FUserOnlineAccount> UserAccount = nullptr;
	FUniqueNetIdPtr* UniqueNetId = nullptr;
	TFunction<void(TSharedPtr<FUserOnlineAccount>)> StateSaver;
};