// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

struct FEdGraphPinType;

namespace UE::BlueprintReferences::Private
{
	/**
	 * Reads a pin type spelled by PinTypeToText. When a named type fails to resolve (for example an
	 * ambiguous native short name), OutResolveError holds the first such reason; it is meaningful only
	 * when this returns false.
	 */
	bool TryReadPinType(const FString& Text, FEdGraphPinType& OutPinType, FString& OutResolveError);
}
