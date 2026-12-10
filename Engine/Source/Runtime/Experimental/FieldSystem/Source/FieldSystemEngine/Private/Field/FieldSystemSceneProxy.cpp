// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Field/FieldSystemSceneProxy.h"

#include "Async/ParallelFor.h"
#include "Engine/Engine.h"
#include "Field/FieldSystemComponent.h"

DEFINE_LOG_CATEGORY_STATIC(FSSP_Log, NoLogging, All);

FFieldSystemSceneProxy::FFieldSystemSceneProxy(UFieldSystemComponent* Component)
	: FPrimitiveSceneProxy(Component)
{
}

FFieldSystemSceneProxy::~FFieldSystemSceneProxy()
{
}

