// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Actor/ActorElementDetailsInterface.h"

#include "Elements/Actor/ActorElementData.h"
#include "GameFramework/Actor.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ActorElementDetailsInterface)

class FActorTypedElementDetailsObject : public ITypedElementDetailsObject
{
public:
	explicit FActorTypedElementDetailsObject(AActor* InActor)
		: ActorPtr(InActor)
	{
	}

	virtual UObject* GetObject() override
	{
		return ActorPtr.Get();
	}

private:
	TWeakObjectPtr<AActor> ActorPtr;
};

TUniquePtr<ITypedElementDetailsObject> UActorElementDetailsInterface::GetDetailsObject(const FTypedElementHandle& InElementHandle)
{
	if (AActor* Actor = ActorElementDataUtil::GetActorFromHandle(InElementHandle))
	{
		return MakeUnique<FActorTypedElementDetailsObject>(Actor);
	}
	return nullptr;
}
