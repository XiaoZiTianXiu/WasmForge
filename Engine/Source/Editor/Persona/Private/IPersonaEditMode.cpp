// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IPersonaEditMode.h"

IPersonaEditMode::IPersonaEditMode()
{
}

IPersonaEditMode::~IPersonaEditMode()
{
}

void IPersonaEditMode::Enter()
{
	FAnimationEditMode::Enter();
}

void IPersonaEditMode::Exit()
{
	FAnimationEditMode::Exit();
}

void IPersonaEditMode::AddReferencedObjects(FReferenceCollector& Collector)
{
	FAnimationEditMode::AddReferencedObjects(Collector);
}
