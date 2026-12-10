// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimecodeSynchronizerFactory.h"

#include "TimecodeSynchronizer.h"

PRAGMA_DISABLE_DEPRECATION_WARNINGS
UTimecodeSynchronizerFactory::UTimecodeSynchronizerFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UTimecodeSynchronizer::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UTimecodeSynchronizerFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	ensure(UTimecodeSynchronizer::StaticClass() == Class);
	ensure(0 != (RF_Public & Flags));
	UTimecodeSynchronizer* TimecodeSynchronizer = NewObject<UTimecodeSynchronizer>(InParent, Name, Flags);
	return TimecodeSynchronizer;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS