// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestDriver.h"

#include "OnlineSubsystemCatchHelper.h"

#include "Helpers/Identity/IdentityGetUniquePlayerIdHelper.h"
#include "Helpers/Identity/IdentityGetUserPrivilegeHelper.h"

#define IDENTITY_TAG "[suite_identity]"
#define EG_IDENTITY_GETUSERPRIVILEGE_TAG IDENTITY_TAG "[getuserprivilege]"

#define IDENTITY_TEST_CASE(x, ...) ONLINESUBSYSTEM_TEST_CASE(x, IDENTITY_TAG __VA_ARGS__)

IDENTITY_TEST_CASE("Verify calling Identity GetUserPrivilege with valid inputs returns the expected result(Success Case)", EG_IDENTITY_GETUSERPRIVILEGE_TAG)
{
	int32 LocalUserNum = 0;
	FUniqueNetIdPtr LocalUniqueNetId = nullptr;
	EUserPrivileges::Type PrivilegeType = EUserPrivileges::Type::CanCommunicateOnline;

	int32 NumUsersToImplicitLogin = 1;

	GetLoginPipeline(NumUsersToImplicitLogin)
		.EmplaceStep<FIdentityGetUniquePlayerIdStep>(LocalUserNum, [&LocalUniqueNetId](FUniqueNetIdPtr InUserId) { LocalUniqueNetId = InUserId; })
		.EmplaceStep<FIdentityGetUserPrivilegeStep>(&LocalUniqueNetId, PrivilegeType);
	
	RunToCompletion();
}
