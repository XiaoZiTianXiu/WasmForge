// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Object/ObjectElementDetailsInterface.h"

#include "Elements/Object/ObjectElementData.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ObjectElementDetailsInterface)

class FObjectTypedElementDetailsObject : public ITypedElementDetailsObject
{
public:
	explicit FObjectTypedElementDetailsObject(UObject* InObject)
		: ObjectPtr(InObject)
	{
	}

	virtual UObject* GetObject() override
	{
		return ObjectPtr.Get();
	}

private:
	TWeakObjectPtr<UObject> ObjectPtr;
};

TUniquePtr<ITypedElementDetailsObject> UObjectElementDetailsInterface::GetDetailsObject(const FTypedElementHandle& InElementHandle)
{
	if (UObject* Object = ObjectElementDataUtil::GetObjectFromHandle(InElementHandle))
	{
		return MakeUnique<FObjectTypedElementDetailsObject>(Object);
	}
	return nullptr;
}
