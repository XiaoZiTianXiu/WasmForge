// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::UAF::Editor
{
	FText GetAttributeDisplayText(const UScriptStruct* InStruct);
	FLinearColor GetAttributeDisplayColor(const UScriptStruct* InStruct);
	
	// Returns all statically registered types AND custom attribute types
	TArray<const UScriptStruct*> GetBoundValueMapTypes();
	
	// Returns all statically registered types AND custom attribute types
	TArray<const UScriptStruct*> GetUnboundValueMapTypes();
}
