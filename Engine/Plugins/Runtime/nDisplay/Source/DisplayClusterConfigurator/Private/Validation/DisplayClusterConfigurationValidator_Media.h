// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Validation/DisplayClusterConfigurationValidator.h"

#include "DisplayClusterConfigurationValidator_Media.generated.h"

class UDisplayClusterICVFXCameraComponent;


/**
 * nDisplay configuration validator
 *
 * Validates media settings
 */
UCLASS()
class DISPLAYCLUSTERCONFIGURATOR_API UDisplayClusterConfigurationValidator_Media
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

	/** Validates media settings for backbuffers (nodes) */
	void Validate_Backbuffer(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData);

	/** Validates media settings for viewports */
	void Validate_Viewports(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData);

	/** Validates media settings for cameras */
	void Validate_Cameras(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData);

private:

	/** Helper validator for the full frame input. Returns valid inputs num. */
	uint32 Validate_Camera_Input_Fullframe(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent);
	/** Helper validator for the tiled input. Returns valid inputs num. */
	uint32 Validate_Camera_Input_Tiled(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent);
	/** Helper validator for the full frame output. Returns valid outputs num. */
	uint32 Validate_Camera_Output_Fullframe(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent);
	/** Helper validator for the tiled output. Returns valid outputs num. */
	uint32 Validate_Camera_Output_Tiled(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent);

private:

	/** Checks if a cluster node with the specified ID exists in the cluster configuration. */
	bool DoesClusterNodeExist(const FString& NodeId) const;

	/** Resets temporary data */
	void ResetTempData();

private:

	/** Configuration data container that is being validated */
	const UDisplayClusterConfigurationData* ConfigDataBeingValidated = nullptr;
};
