// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "Containers/ContainersFwd.h"
#include "VerseVM/VVMClass.h"

class UStruct;
class FProperty;
class UFunction;
class UEnum;

namespace Verse
{

struct FAllocationContext;
struct VValue;
class CAttributeValue;
class FDefinition;
class ICustomAttributeHandler;

AUTORTFM_DISABLE void InvokeAttributeHandler(FAllocationContext Context, VValue AttributeValue, VClass& Class, UStruct* Struct, TArray<FString>& OutErrors);
AUTORTFM_DISABLE void InvokeAttributeHandler(FAllocationContext Context, VValue AttributeValue, VArchetype::VEntry& Entry, FProperty* Property, TArray<FString>& OutErrors);

};     // namespace Verse
#endif // WITH_VERSE_VM
