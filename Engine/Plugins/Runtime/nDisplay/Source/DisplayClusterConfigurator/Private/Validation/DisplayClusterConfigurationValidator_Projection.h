// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Validation/DisplayClusterConfigurationValidator.h"

#include "DisplayClusterConfigurationValidator_Projection.generated.h"

class UDisplayClusterConfigurationViewport;


/**
 * nDisplay configuration validator
 *
 * Validates viewport projection policies: policy types, the components and files their parameters name, and MPCDI
 * buffers and regions. EasyBlend, VIOSO and domeprojection files are only checked for existence.
 */
UCLASS()
class DISPLAYCLUSTERCONFIGURATOR_API UDisplayClusterConfigurationValidator_Projection
	: public UDisplayClusterConfigurationValidator
{
	GENERATED_BODY()

public:

	//~ Begin UDisplayClusterConfigurationValidator
	virtual EValidationPhase GetValidationPhase() const override;
	virtual FText GetValidatorName() const override;
	virtual void Validate(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData) override;
	//~ End UDisplayClusterConfigurationValidator

private:

	/** Validates the projection policy of one viewport */
	void Validate_Viewport(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationViewport* Viewport, const TArray<FString>& SupportedTypes);

	/** Whether the blueprint has a component (native or added in the Blueprint) with this name */
	static bool DoesComponentExist(const UDisplayClusterBlueprint* DCBlueprint, const FString& ComponentName);
};
