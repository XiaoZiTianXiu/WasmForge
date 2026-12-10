// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Delegates/DelegateCombinations.h"

class IAvalancheInteractiveToolsModule;

DECLARE_MULTICAST_DELEGATE_OneParam(FAvaInteractiveToolsRegisterCategoriesDelegate, IAvalancheInteractiveToolsModule*)
DECLARE_MULTICAST_DELEGATE_OneParam(FAvaInteractiveToolsRegisterToolsDelegate, IAvalancheInteractiveToolsModule*);

class AVALANCHEINTERACTIVETOOLS_API FAvaInteractiveToolsDelegates
{
public:
	static FAvaInteractiveToolsRegisterToolsDelegate& GetRegisterToolsDelegate();

	static FAvaInteractiveToolsRegisterCategoriesDelegate& GetRegisterCategoriesDelegate();
};
