// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MyAutoRTFMTestObject.h"

UMyAutoRTFMTestObject::FConstructorCallback* UMyAutoRTFMTestObject::ConstructorCallback = nullptr;

UMyAutoRTFMTestObject::UMyAutoRTFMTestObject(const FObjectInitializer& ObjectInitializer /* = FObjectInitializer::Get() */) : Value(42)
{
	UObject* const Obj = ObjectInitializer.GetObj();
	UObject* const Outer = Obj->GetOuter();

	if (Outer->IsA<UMyAutoRTFMTestObject>())
	{
		UMyAutoRTFMTestObject* const OuterAsType = static_cast<UMyAutoRTFMTestObject*>(Outer);
		OuterAsType->Value += 13;
	}

	if (ConstructorCallback)
	{
		ConstructorCallback(ObjectInitializer, *this);
	}
}
