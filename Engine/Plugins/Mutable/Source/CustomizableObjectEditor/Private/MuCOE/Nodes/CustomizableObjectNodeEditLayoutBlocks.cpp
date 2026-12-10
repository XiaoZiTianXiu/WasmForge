// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CustomizableObjectNodeModifierEditLayoutBlocks.h"


#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


UCustomizableObjectNodeModifierEditLayoutBlocks::UCustomizableObjectNodeModifierEditLayoutBlocks()
	: Super()
{
	Layout = CreateDefaultSubobject<UCustomizableObjectLayout>(FName("CustomizableObjectLayout"));
	Layout->Blocks.Empty();
}

#undef LOCTEXT_NAMESPACE

