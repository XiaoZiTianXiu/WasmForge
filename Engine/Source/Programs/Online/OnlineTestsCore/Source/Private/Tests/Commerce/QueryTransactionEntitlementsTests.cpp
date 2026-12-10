// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OnlineCatchHelper.h"

#define COMMERCE_TAG "[suite_commerce]"

#define COMMERCE_TEST_CASE(x, ...) ONLINE_TEST_CASE(x, COMMERCE_TAG __VA_ARGS__)

COMMERCE_TEST_CASE("Verify that QueryTransactionEntitlements returns a fail message if the local user is not logged in")
{
	// TODO
}

COMMERCE_TEST_CASE("Verify that QueryTransactionEntitlements returns a fail message of the given local user ID does not match the actual local user ID")
{
	// TODO
}

COMMERCE_TEST_CASE("Verify that QueryTransactionEntitlements returns the correct list of entitlements when given an existing TransactionId and caches them")
{
	// TODO
}

COMMERCE_TEST_CASE("Verify that QueryTransactionEntitlements returns a fail message when given a nonexisting TransactionId")
{
	// TODO
}
