// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UBlueprint;

namespace UE::NamingTokens::Utils::Editor::Private
{
	/** Create the default function token name to use, before unique naming adjustments. */
	FString CreateBaseTokenFunctionName(const FString& InTokenKey);
	
	/** Creates a new k2 graph in a blueprint for a given token key. */
	FName CreateNewTokenGraph(UBlueprint* InBlueprint, const FString& InTokenKey);
}
