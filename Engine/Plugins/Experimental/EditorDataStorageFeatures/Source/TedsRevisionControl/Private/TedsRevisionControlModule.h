// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "Modules/ModuleManager.h"
#include "UObject/GCObject.h"

class FReferenceCollector;

class FTedsRevisionControlModule : public IModuleInterface, public FGCObject
{
public:
	~FTedsRevisionControlModule() override = default;

	//
	// IModuleInterface
	//

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;


	//
	// FGCObject
	//

	void AddReferencedObjects(FReferenceCollector& Collector) override;
	FString GetReferencerName() const override;

private:
	FDelegateHandle OverlayStatesChangedHandle;
	FDelegateHandle OverlayColorsChangedHandle;
};
