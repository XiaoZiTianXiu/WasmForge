// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AnimNode/UAFRunAnimNodeComponent.h"
#include "Factory/SystemFactory.h"
#include "Factory/UAFSystemFactoryParams.h"
#include "Module/AnimNextModule.h"
#include "Modules/ModuleManager.h"
#include "StructUtils/StructView.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"

#include <catch2/catch_test_macros.hpp>

// Verifies a system that runs a single anim node builds on the fly from FUAFSystemFactoryAsset_AnimNode (proving
// FUAFAnimNodeDescEx works as a public variable and the anim-node-host system builds).
TEST_CASE("FUAFRunAnimNodeComponent.HostSystemBuilds", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// The factory is registered in UAFAnimNode's StartupModule; ensure it has run in the test harness.
	FModuleManager::Get().LoadModuleChecked(TEXT("UAFAnimNode"));

	const FUAFSystemFactoryAsset_AnimNode Asset{ FUAFAnimNodeDescEx() };

	FUAFSystemFactoryParams Params = FSystemFactory::GetDefaultParamsForAsset(TConstStructView<FUAFSystemFactoryAsset>(Asset));
	const UUAFSystem* System = FSystemFactory::BuildSystem(Params.GetBuilder());

	REQUIRE(System != nullptr);
}
