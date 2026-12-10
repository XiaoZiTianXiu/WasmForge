// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Logic/Services/Interfaces/ISubmitToolService.h"
#include "Models/PreflightData.h"
#include "Models/SCFile.h"
#include "Parameters/SubmitToolParameters.h"

class FSubmitToolServiceProvider;

class ISubmitToolExtensions : public ISubmitToolService
{
public:
	virtual TOptional<FPreflightTemplateDefinition> SelectPreflightTemplate(
		const TArray<FSCFileRef>& InFilesInCL,
		const TSharedPtr<FSubmitToolServiceProvider>& InServiceProvider,
		const FHordeParameters& InHordeParams) const = 0;
};

Expose_TNameOf(ISubmitToolExtensions);
