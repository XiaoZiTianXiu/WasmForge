// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/ConsoleVariablesEditorFactory.h"

#include "AssetToolsModule.h"

#include "ConsoleVariablesAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ConsoleVariablesEditorFactory)

#define LOCTEXT_NAMESPACE "ConsoleVariablesEditorFactory"

UConsoleVariablesEditorFactory::UConsoleVariablesEditorFactory()
{
	SupportedClass = UConsoleVariablesAsset::StaticClass();

	// This factory manufacture new objects from scratch.
	bCreateNew = true;

	// This factory will open the editor for each new object.
	bEditAfterNew = true;
}

UObject* UConsoleVariablesEditorFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UConsoleVariablesAsset>(InParent, InClass, InName, Flags);
}

bool UConsoleVariablesEditorFactory::ShouldShowInNewMenu() const
{
	return true;
}

#undef LOCTEXT_NAMESPACE
