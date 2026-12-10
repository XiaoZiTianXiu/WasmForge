// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Component/ComponentElementDetailsInterface.h"

#include "Components/ActorComponent.h"
#include "Elements/Component/ComponentElementData.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ComponentElementDetailsInterface)

class FComponentTypedElementDetailsObject : public ITypedElementDetailsObject
{
public:
	explicit FComponentTypedElementDetailsObject(UActorComponent* InComponent)
		: ComponentPtr(InComponent)
	{
	}

	virtual UObject* GetObject() override
	{
		return ComponentPtr.Get();
	}

private:
	TWeakObjectPtr<UActorComponent> ComponentPtr;
};

TUniquePtr<ITypedElementDetailsObject> UComponentElementDetailsInterface::GetDetailsObject(const FTypedElementHandle& InElementHandle)
{
	if (UActorComponent* Component = ComponentElementDataUtil::GetComponentFromHandle(InElementHandle))
	{
		return MakeUnique<FComponentTypedElementDetailsObject>(Component);
	}
	return nullptr;
}
