// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ClassRememberer.h"

#include "PropertyHandle.h"

namespace UE::ConcertReplicationScriptingEditor
{
	const UClass* FClassRememberer::GetLastUsedContextClassFor(IPropertyHandle& Property) const
	{
		const FString PropertyPath(Property.GetPropertyPath());
		const TWeakObjectPtr<const UClass>* LastBoundClass = PropertyToLastUsedClass.Find(PropertyPath);
		const TWeakObjectPtr<const UClass> ClassToUse = LastBoundClass ? *LastBoundClass : LastSelectedClass;
		return ClassToUse.IsValid() ? ClassToUse.Get() : nullptr;
	}
	
	void FClassRememberer::OnUseClass(IPropertyHandle& Property, const UClass* Class)
	{
		if (Class)
		{
			LastSelectedClass = Class;
			const FString PropertyPath(Property.GetPropertyPath());
			PropertyToLastUsedClass.Add(PropertyPath, Class);
		}
	}
}
