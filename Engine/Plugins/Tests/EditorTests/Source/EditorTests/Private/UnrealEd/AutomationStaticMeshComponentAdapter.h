// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StaticMeshComponentAdapter.h"
#include "UObject/Package.h"

/** Adapter which supplies the transient package as outer to store the data in, used for automation testing */
class FAutomationStaticMeshComponentAdapter : public FStaticMeshComponentAdapter
{
public:
	FAutomationStaticMeshComponentAdapter(UStaticMeshComponent* InStaticMeshComponent) : FStaticMeshComponentAdapter(InStaticMeshComponent) {}
	virtual UPackage* GetOuter() const override
	{
		return GetTransientPackage();
	}
};