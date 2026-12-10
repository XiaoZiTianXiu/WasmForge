// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGComputeSourceFactory.h"

#include "Compute/PCGComputeSource.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGComputeSourceFactory)

UPCGComputeSourceFactory::UPCGComputeSourceFactory()
{
	SupportedClass = UPCGComputeSource::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UPCGComputeSourceFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UPCGComputeSource>(InParent, InClass, InName, Flags);
}
