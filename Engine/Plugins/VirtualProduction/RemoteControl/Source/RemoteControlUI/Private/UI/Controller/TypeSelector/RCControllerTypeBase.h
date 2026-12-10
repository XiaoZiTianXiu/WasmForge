// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Delegates/DelegateCombinations.h"
#include "Templates/SharedPointer.h"

namespace UE::RemoteControl::UI::Private
{

struct FRCControllerPropertyInfo;

class FRCControllerTypeBase
{
public:
	using ItemType = TSharedPtr<FRCControllerPropertyInfo>;

	DECLARE_DELEGATE_OneParam(FOnTypeSelected, ItemType)
};

} // UE::RemoteControl::UI::Private
