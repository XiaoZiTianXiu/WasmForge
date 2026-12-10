// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Actor/ActorElementHierarchyInterface.h"

#include "Elements/Actor/ActorElementData.h"
#include "GameFramework/Actor.h"

#include "Elements/Framework/EngineElementsLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ActorElementHierarchyInterface)

void UActorElementHierarchyInterface::GetChildElements(const FTypedElementHandle& InElementHandle, TArray<FTypedElementHandle>& OutElementHandles, const bool bAllowCreate)
{
	if (AActor* Actor = ActorElementDataUtil::GetActorFromHandle(InElementHandle))
	{
#if WITH_EDITOR
		for (UActorComponent* Component : Actor->GetComponents())
		{
			FTypedElementHandle ComponentHandle = Component ? UEngineElementsLibrary::AcquireEditorComponentElementHandle(Component, bAllowCreate) : FTypedElementHandle();
			if (ComponentHandle)
			{
				OutElementHandles.Add(MoveTemp(ComponentHandle));
			}
		}
#endif	// WITH_EDITOR
	}
}

