// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Utility/Error.h"
#include "Control/Capabilities/Capability.h"

#include "Dom/JsonObject.h"

class FString;

#define CPS_API CAPTUREPROTOCOLSTACK_API

namespace UE::CaptureManager
{
struct FCapabilityUtilities
{
	static CPS_API TProtocolResult<void> TypeStringToEnum(const FString& InTypeString, ECapabilityValue::Type& OutType);
	static CPS_API TProtocolResult<void> ValueFromJsonObject(const TSharedPtr<FJsonObject>& InJsonObject,
															 const FString& InKey,
															 const ECapabilityValue::Type InType,
															 FCapabilityValue& OutValue);
	static CPS_API void SetProperJsonFieldType(const FString& InKey,
											   const FCapabilityValue& InValue,
											   TSharedPtr<FJsonObject>& OutJsonObjectPtr);

	static CPS_API ECapabilityValue::Type TypeFromVariant(const FCapabilityValue& InValue);
};
} // namespace UE::CaptureManager
