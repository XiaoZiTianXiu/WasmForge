// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CatSoundWaveContainerFactory.h"

#include "CatSoundWaveContainer.h"

UCatSoundWaveContainerFactory::UCatSoundWaveContainerFactory()
{
	SupportedClass = UCatSoundWaveContainer::StaticClass();
	bCreateNew = true;
	bText = false;
	bEditorImport = false;
}

UObject* UCatSoundWaveContainerFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* /*Context*/, FFeedbackContext* /*Warn*/)
{
	return NewObject<UCatSoundWaveContainer>(InParent, InName, Flags);
}
