// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameFramework/InputDevicePropertyHandle.h"

////////////////////////////////////////////////////////
// FInputDevicePropertyHandle

#include UE_INLINE_GENERATED_CPP_BY_NAME(InputDevicePropertyHandle)

FInputDevicePropertyHandle FInputDevicePropertyHandle::InvalidHandle(0);

FInputDevicePropertyHandle::FInputDevicePropertyHandle()
	: InternalId(0)
{

}

FInputDevicePropertyHandle::FInputDevicePropertyHandle(uint32 InInternalID)
	: InternalId(InInternalID)
{

}

bool FInputDevicePropertyHandle::operator==(const FInputDevicePropertyHandle& Other) const
{
	return InternalId == Other.InternalId;
}

bool FInputDevicePropertyHandle::operator!=(const FInputDevicePropertyHandle& Other) const
{
	return InternalId != Other.InternalId;
}

uint32 FInputDevicePropertyHandle::GetTypeHash() const
{
	return ::GetTypeHash(InternalId);
}

uint32 GetTypeHash(const FInputDevicePropertyHandle& InHandle)
{
	return InHandle.GetTypeHash();
}

FString FInputDevicePropertyHandle::ToString() const
{
	return IsValid() ? FString::FromInt(InternalId) : TEXT("Invalid");
}

bool FInputDevicePropertyHandle::IsValid() const
{
	return InternalId != FInputDevicePropertyHandle::InvalidHandle.InternalId;
}

FInputDevicePropertyHandle FInputDevicePropertyHandle::AcquireValidHandle()
{
	// 0 is the "Invalid" index for these handles. Start them at 1
	static uint32 GHandleIndex = 1;

	return FInputDevicePropertyHandle(++GHandleIndex);
}
