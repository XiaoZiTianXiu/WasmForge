// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Types/MVVMBindingMode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MVVMBindingMode)


namespace UE::MVVM
{

	bool IsForwardBinding(EMVVMBindingMode Mode)
	{
		//OneTimeToDestination || OneWayToDestination || TwoWay
		return static_cast<uint8>(Mode) <= static_cast<uint8>(EMVVMBindingMode::TwoWay);
	}

	bool IsBackwardBinding(EMVVMBindingMode Mode)
	{
		//OneTimeToSource || OneWayToSource || TwoWay
		return static_cast<uint8>(Mode) >= static_cast<uint8>(EMVVMBindingMode::TwoWay);
	}

	bool IsOneTimeBinding(EMVVMBindingMode Mode)
	{
		return Mode == EMVVMBindingMode::OneTimeToDestination || Mode == EMVVMBindingMode::OneTimeToSource;
	}

} //namespace

