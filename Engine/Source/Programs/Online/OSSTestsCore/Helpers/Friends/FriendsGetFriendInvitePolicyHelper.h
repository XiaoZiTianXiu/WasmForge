// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "TestDriver.h"
#include "TestHarness.h"

#include "OnlineSubsystem.h"

struct FFriendsGetFriendInvitePolicyStep : public FTestPipeline::FStep
{
	FFriendsGetFriendInvitePolicyStep(FUniqueNetIdPtr* InLocalUserId, const EFriendInvitePolicy& InLocalExpectedInvitePolicy)
		: UserId(InLocalUserId)
		, ExpectedInvitePolicy(InLocalExpectedInvitePolicy)
	{}

	virtual ~FFriendsGetFriendInvitePolicyStep() = default;

	enum class EState { Init, GetFriendInvitePolicyCall, GetFriendInvitePolicyCalled, ClearDelegates, Done } State = EState::Init;

	virtual EContinuance Tick(IOnlineSubsystem* OnlineSubsystem) override
	{

		switch (State)
		{
		case EState::Init:
		{
			OnlineFriendsPtr = OnlineSubsystem->GetFriendsInterface();
			REQUIRE(OnlineFriendsPtr != nullptr);

			State = EState::GetFriendInvitePolicyCall;
			break;
		}
		case EState::GetFriendInvitePolicyCall:
		{
			State = EState::GetFriendInvitePolicyCalled;
			EFriendInvitePolicy Result = OnlineFriendsPtr->GetFriendInvitePolicy(*UserId->Get());

			CHECK(Result == ExpectedInvitePolicy);
			break;
		}
		case EState::GetFriendInvitePolicyCalled:
		{
			State = EState::ClearDelegates;
			break;
		}
		case EState::ClearDelegates:
		{
			State = EState::Done;
			break;
		}
		case EState::Done:
		{
			return EContinuance::Done;
		}
		}

		return EContinuance::ContinueStepping;
	}

protected:
	FUniqueNetIdPtr* UserId = nullptr;
	EFriendInvitePolicy ExpectedInvitePolicy = EFriendInvitePolicy::InvalidOrMax;
	IOnlineFriendsPtr OnlineFriendsPtr = nullptr;
};
