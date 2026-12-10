// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/IDelegateInstance.h"
#include "GameFramework/Actor.h"
#include "HAL/Platform.h"
#include "Templates/SharedPointer.h"

class ULevel;

/** Used to resolve underlying actors in the scene */
class ICEClonerSceneTreeCustomResolver : public TSharedFromThis<ICEClonerSceneTreeCustomResolver>
{
public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnActorHierarchyChanged, AActor* /** InActor */)
	virtual ~ICEClonerSceneTreeCustomResolver() = default;
	virtual void Activate() = 0;
	virtual void Deactivate() = 0;
	virtual bool GetDirectChildrenActor(AActor* InActor, TArray<AActor*>& OutActors) const = 0;
	virtual FOnActorHierarchyChanged::RegistrationType& OnActorHierarchyChanged() = 0;
};