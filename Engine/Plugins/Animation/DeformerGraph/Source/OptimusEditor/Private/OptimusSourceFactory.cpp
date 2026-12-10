// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OptimusSourceFactory.h"
#include "OptimusSource.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(OptimusSourceFactory)

UOptimusSourceFactory::UOptimusSourceFactory()
{
	SupportedClass = UOptimusSource::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UOptimusSourceFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UOptimusSource* Kernel = NewObject<UOptimusSource>(InParent, InClass, InName, Flags);

	return Kernel;
}
