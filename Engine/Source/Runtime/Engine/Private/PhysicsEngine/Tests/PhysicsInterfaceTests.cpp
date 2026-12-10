// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Physics/Experimental/PhysInterface_Chaos.h"
#include "PhysicsInterfaceTypesCore.h"
#if WITH_EDITOR
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhysicsInterfaceTest, "System.Physics.Interface.ObjectCreation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPhysicsInterfaceTest::RunTest(const FString& Parameters)
{
	FPhysicsActorHandle ActorHandle;
	FPhysicsInterface::CreateActor(FActorCreationParams(), ActorHandle);
	// TODO: Make some assertions
	FPhysicsInterface::ReleaseActor(ActorHandle);
	// TODO: Make some more assertions
	return true;
}

