// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Variables/AnimNextSharedVariables.h"
#include "Variables/UAFVariableScope.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{

TEST_CASE("VariableScope::HelperTruthTable", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;

	SECTION("Input: externally accessible, cross-asset visible")
	{
		REQUIRE(IsExternallyAccessible(EUAFVariableScope::Input));
		REQUIRE(IsCrossAssetVisible(EUAFVariableScope::Input));
	}

	SECTION("Internal: cross-asset visible only")
	{
		REQUIRE_FALSE(IsExternallyAccessible(EUAFVariableScope::Internal));
		REQUIRE(IsCrossAssetVisible(EUAFVariableScope::Internal));
	}

	SECTION("Local: invisible outside the defining asset")
	{
		REQUIRE_FALSE(IsExternallyAccessible(EUAFVariableScope::Local));
		REQUIRE_FALSE(IsCrossAssetVisible(EUAFVariableScope::Local));
	}

	SECTION("Parameter: behaves as Internal")
	{
		REQUIRE_FALSE(IsExternallyAccessible(EUAFVariableScope::Parameter));
		REQUIRE_FALSE(IsExternallyWritable(EUAFVariableScope::Parameter));
		REQUIRE(IsCrossAssetVisible(EUAFVariableScope::Parameter));
		REQUIRE(IsAnimationWritable(EUAFVariableScope::Parameter));
	}

	SECTION("IsParameter: Parameter only")
	{
		REQUIRE(IsParameter(EUAFVariableScope::Parameter));
		REQUIRE_FALSE(IsParameter(EUAFVariableScope::Input));
		REQUIRE_FALSE(IsParameter(EUAFVariableScope::Internal));
		REQUIRE_FALSE(IsParameter(EUAFVariableScope::Local));
		REQUIRE_FALSE(IsParameter(EUAFVariableScope::Output));
	}
}

TEST_CASE("VariableScope::UnknownNameDefaultsToInternal", "[UAF][unit][MustPass]")
{
	// Assets compiled before scope data existed have no entry in VariableScopes;
	// unknown names must resolve to the legacy cross-asset-visible scope.
	UUAFSharedVariables* Asset = NewObject<UUAFSharedVariables>(GetTransientPackage());
	REQUIRE(Asset != nullptr);
	CHECK(Asset->GetVariableScope(TEXT("NonExistentVariable")) == EUAFVariableScope::Internal);
}

} // namespace UE::UAF::Tests
