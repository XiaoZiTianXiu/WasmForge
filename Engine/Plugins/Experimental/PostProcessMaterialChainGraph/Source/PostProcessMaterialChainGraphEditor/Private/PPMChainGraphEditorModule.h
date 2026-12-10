// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPPMChainGraphEditorModule.h"
#include "CoreMinimal.h"


class FPPMChainGraphEditorModule : public IPPMChainGraphEditorModule, public TSharedFromThis<FPPMChainGraphEditorModule>
{
public:

	virtual ~FPPMChainGraphEditorModule() = default;

	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface interface
};

