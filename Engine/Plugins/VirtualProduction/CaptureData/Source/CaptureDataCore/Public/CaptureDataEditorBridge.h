// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UObject;

namespace UE::CaptureManager
{

class ICaptureDataEditorBridge : public IModuleInterface
{
public:
	virtual void DeferMarkDirty(TWeakObjectPtr<UObject> InObject) = 0;
};

} // namespace UE::CaptureManager

