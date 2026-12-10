// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UnrealType.h"

class FProperty;
class FStructProperty;
class UObject;

namespace UE::ControlRigEditor
{
	/** Utility to raise out pre - / post property changed events for arbitrary properties */
	struct FAnimDetailsScopedPropertyChangedEvent
		: FNoncopyable
	{
		/** Instantiates a scoped property change for object properties */
		FAnimDetailsScopedPropertyChangedEvent(UObject& Object, FProperty& InProperty);

		///** Instantiates a scoped property change for struct properties */
		FAnimDetailsScopedPropertyChangedEvent(UObject& Object, FStructProperty& InStructProperty, FProperty& InProperty);

		/** Instantiates a scoped property change for a property path */
		FAnimDetailsScopedPropertyChangedEvent(UObject& Object, const FString& InPropertyPath, FProperty& InProperty);

		~FAnimDetailsScopedPropertyChangedEvent();

	private:
		/** Initializes the ObjectsToNotify member */
		void InitObjectToNotify(UObject& Object);

		/** Initializes the property chain from a property path */
		void InitPropertyChain(UObject& Object, const FString& InPropertyPath);

		/** The property that is being changed */
		FProperty& Property;

		/** The property chain for which the event is raised */
		FEditPropertyChain PropertyChain;

		/** Objects that should be notified of the property change */
		TArray<UObject*> ObjectsToNotify;
	};
}
