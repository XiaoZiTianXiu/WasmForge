// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/** Interface implemented by objects that hold a persona toolkit */
class IHasPersonaToolkit
{
public:
	/** Get the toolkit held by this object */
	virtual TSharedRef<class IPersonaToolkit> GetPersonaToolkit() const = 0;
};
