// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "WorldPartition/ContentBundle/ContentBundleEditorSubsystemInterface.h"
#include "CoreGlobals.h"

#if WITH_EDITOR

IContentBundleEditorSubsystemInterface* IContentBundleEditorSubsystemInterface::Instance = nullptr;

void IContentBundleEditorSubsystemInterface::SetInstance(IContentBundleEditorSubsystemInterface* InInstance)
{ 
	check(InInstance == nullptr || Instance == nullptr); 
	Instance = InInstance; 
}

#endif
