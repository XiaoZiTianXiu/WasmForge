// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "TestDriver.h"
#include "TestHarness.h"

#include "Interfaces/OnlineSessionInterface.h"
#include "OnlineSubsystem.h"
#include "OnlineSessionSettings.h"

struct FSessionGetSessionStateStep : public FTestPipeline::FStep
{
	FSessionGetSessionStateStep(FName InSessionName, const EOnlineSessionState::Type InExpectedSessionState)
		: SessionName(InSessionName)
		, ExpectedSessionState(InExpectedSessionState)
	{}

	virtual ~FSessionGetSessionStateStep() = default;

	virtual EContinuance Tick(IOnlineSubsystem* OnlineSubsystem) override
	{
		OnlineSessionPtr = OnlineSubsystem->GetSessionInterface();
		REQUIRE(OnlineSessionPtr != nullptr);

		EOnlineSessionState::Type SessionState = OnlineSessionPtr->GetSessionState(SessionName);
		CHECK(SessionState == ExpectedSessionState);

		return EContinuance::Done;
	}

protected:
	FName SessionName = {};
	EOnlineSessionState::Type ExpectedSessionState = EOnlineSessionState::Type::NoSession;
	IOnlineSessionPtr OnlineSessionPtr = nullptr;
};