// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/StructOnScope.h"

class FProperty;
class UScriptStruct;
struct FRemoteControlProtocolEntity;

namespace UE::RemoteControl::ProtocolEntityProcessor
{
	/** Returns true if the script struct supports masking */
	bool DoesScriptStructSupportMasking(const UScriptStruct* InStruct);

	/** Returns true if the property supports masking. */
	bool DoesPropertySupportMasking(const FProperty* Property);

	/** Processes provided entities and their respective protocol values */
	REMOTECONTROL_API void ProcessEntities(const TMap<TSharedPtr<TStructOnScope<FRemoteControlProtocolEntity>>, double>& EntityToValueMap);
}
