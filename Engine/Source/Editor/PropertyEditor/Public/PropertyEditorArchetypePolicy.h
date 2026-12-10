// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreFwd.h"

namespace PropertyEditorPolicy
{
	class IArchetypePolicy
	{
	public:
		virtual UObject* GetArchetypeForObject(const UObject* Object) const = 0;
	};

	PROPERTYEDITOR_API UObject* GetArchetype(const UObject* Object);
	PROPERTYEDITOR_API void RegisterArchetypePolicy(IArchetypePolicy* Policy);
	PROPERTYEDITOR_API void UnregisterArchetypePolicy(IArchetypePolicy* Policy);
}