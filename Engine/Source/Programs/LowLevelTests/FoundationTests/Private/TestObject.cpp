// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestObject.h"
#include "UObject/CoreNet.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TestObject)

UTestInterface::UTestInterface(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
}

UObject* UTestObject::GetStrongObjectReference()
{
    return StrongObjectReference;
}

int32 UTestObject::GetBPOverrideableValue_Implementation()
{
    return 17;
}

FName UTestObject::GetNumberedName(FName BaseName, int32 InNumber)
{
    return FName(BaseName, InNumber);
}

void UTestObject::OnRep_StrongObjectReference()
{
}

void UTestObject::GetLifetimeReplicatedProps(TArray< FLifetimeProperty >& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    OutLifetimeProps.Emplace(UTestObject::StaticClass()->FindPropertyByName("StrongObjectReference")->RepIndex);
}