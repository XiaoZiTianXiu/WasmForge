// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TickableEditorObject.h"
#include "Tickable.h"

FTickableObjectBase::FTickableStatics& FTickableEditorObject::GetStatics()
{
	static FTickableStatics Singleton;
	return Singleton;
}

FTickableObjectBase::FTickableStatics& FTickableCookObject::GetStatics()
{
	static FTickableStatics Singleton;
	return Singleton;
}

FTickableObjectBase* FTickableEditorObject::ObjectBeingTicked = nullptr;
FTickableObjectBase* FTickableCookObject::ObjectBeingTicked = nullptr;

