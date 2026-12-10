// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreFwd.h"

class FProperty;
class FEditPropertyChain;

namespace PropertyEditorPolicy
{
	class IEditConstPolicy
	{
	public:
		virtual bool CanEditProperty(const FEditPropertyChain& PropertyChain, const UObject* Object) const = 0;
		virtual bool CanEditProperty(const FProperty* Property, const UObject* Object) const = 0;
	};

	PROPERTYEDITOR_API bool IsPropertyEditConst(const FEditPropertyChain& PropertyChain, UObject* Object);
	PROPERTYEDITOR_API bool IsPropertyEditConst(const FProperty* Property, UObject* Object);
	PROPERTYEDITOR_API void RegisterEditConstPolicy(IEditConstPolicy* Policy);
	PROPERTYEDITOR_API void UnregisterEditConstPolicy(IEditConstPolicy* Policy);
}