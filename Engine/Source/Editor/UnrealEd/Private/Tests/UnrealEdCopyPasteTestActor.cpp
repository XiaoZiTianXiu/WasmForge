// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealEdCopyPasteTestActor.h"

AUnrealEdCopyPasteTestActor::AUnrealEdCopyPasteTestActor()
{
	TestComponent = CreateDefaultSubobject<USceneComponent>(TEXT("TestComponent"));
	RootComponent = TestComponent;
}

void AUnrealEdCopyPasteTestActor::PostEditImport()
{
	Super::PostEditImport();

	++PostEditImportCallCount;
	bRootComponentRegisteredAtLastPostEditImport = RootComponent != nullptr && RootComponent->IsRegistered();
	bPostRegisterFiredBeforeLastPostEditImport = bPostRegisterFiredSinceLastPreEdit;
}

void AUnrealEdCopyPasteTestActor::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();

	bPostRegisterFiredSinceLastPreEdit = true;
}

void AUnrealEdCopyPasteTestActor::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);

	bPostRegisterFiredSinceLastPreEdit = false;
}
