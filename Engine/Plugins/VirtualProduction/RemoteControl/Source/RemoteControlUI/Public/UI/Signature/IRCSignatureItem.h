// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "UObject/WeakObjectPtrTemplatesFwd.h"

class UObject;

/** Interface for external implementations to interact with the Signature View Model */
class IRCSignatureItem
{
public:
	virtual void ApplySignature(TConstArrayView<TWeakObjectPtr<UObject>> InObjects) = 0;
};
