// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DMXPIEManager.h"

#include "DMXSubsystem.h"
#include "Editor.h"


FDMXPIEManager::FDMXPIEManager()
{
	FEditorDelegates::BeginPIE.AddRaw(this, &FDMXPIEManager::OnBeginPIE);
	FEditorDelegates::EndPIE.AddRaw(this, &FDMXPIEManager::OnEndPIE);
}

FDMXPIEManager::~FDMXPIEManager()
{
	FEditorDelegates::BeginPIE.RemoveAll(this);
	FEditorDelegates::EndPIE.RemoveAll(this);
}

void FDMXPIEManager::OnBeginPIE(const bool bIsSimulating)
{
	UDMXSubsystem::ClearDMXBuffers();
}

void FDMXPIEManager::OnEndPIE(const bool bIsSimulating)
{
	UDMXSubsystem::ClearDMXBuffers();
}
