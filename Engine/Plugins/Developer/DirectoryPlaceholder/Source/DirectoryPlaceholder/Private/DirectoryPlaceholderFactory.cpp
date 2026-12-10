// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DirectoryPlaceholderFactory.h"
#include "DirectoryPlaceholder.h"

#define LOCTEXT_NAMESPACE "DirectoryPlaceholderFactory"

UDirectoryPlaceholderFactory::UDirectoryPlaceholderFactory()
{
	SupportedClass = UDirectoryPlaceholder::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

bool UDirectoryPlaceholderFactory::CanCreateNew() const
{
	return true;
}

UObject* UDirectoryPlaceholderFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	check(Class->IsChildOf(UDirectoryPlaceholder::StaticClass()));
	return NewObject<UDirectoryPlaceholder>(InParent, Class, Name, Flags);
}

#undef LOCTEXT_NAMESPACE
