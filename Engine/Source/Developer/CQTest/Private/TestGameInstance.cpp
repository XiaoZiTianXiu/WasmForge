// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestGameInstance.h"
#include "Engine/Engine.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TestGameInstance)

UTestGameInstance::UTestGameInstance(const FObjectInitializer& InObjectInitializer)
	: Super(InObjectInitializer)
{
}

void UTestGameInstance::InitializeForTest(UWorld& InWorld) {
	FWorldContext* TestWorldContext = GEngine->GetWorldContextFromWorld(&InWorld);
	check(TestWorldContext);
	WorldContext = TestWorldContext;

	WorldContext->OwningGameInstance = this;
	InWorld.SetGameInstance(this);

	Init();
}
