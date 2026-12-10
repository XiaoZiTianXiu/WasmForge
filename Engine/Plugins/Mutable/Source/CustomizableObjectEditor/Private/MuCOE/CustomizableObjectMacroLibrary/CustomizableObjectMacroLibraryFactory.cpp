// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/CustomizableObjectMacroLibrary/CustomizableObjectMacroLibraryFactory.h"

#include "MuCOE/CustomizableObjectGraph.h"
#include "MuCOE/CustomizableObjectMacroLibrary/CustomizableObjectMacroLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectMacroLibraryFactory)

UCustomizableObjectMacroLibraryFactory::UCustomizableObjectMacroLibraryFactory() 
{
	SupportedClass = UCustomizableObjectMacroLibrary::StaticClass();
	bEditAfterNew = true;
}

UObject* UCustomizableObjectMacroLibraryFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UCustomizableObjectMacroLibrary* NewMacroLibrary = NewObject<UCustomizableObjectMacroLibrary>(InParent, Class, Name, Flags, Context);
	
	if (NewMacroLibrary)
	{
		NewMacroLibrary->AddMacro();
	}

	return NewMacroLibrary;
}

bool UCustomizableObjectMacroLibraryFactory::CanCreateNew() const
{
	return true;
}
