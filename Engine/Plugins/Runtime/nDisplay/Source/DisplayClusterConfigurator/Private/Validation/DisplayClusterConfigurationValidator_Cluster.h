// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Validation/DisplayClusterConfigurationValidator.h"

#include "DisplayClusterConfigurationValidator_Cluster.generated.h"


/**
 * nDisplay configuration validator
 *
 * Validates the cluster topology and viewport configuration
 */
UCLASS()
class DISPLAYCLUSTERCONFIGURATOR_API UDisplayClusterConfigurationValidator_Cluster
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

	/** Makes sure the cluster has any nodes */
	bool Validate_NodeExists(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData);

	/** Makes sure the primary node is set */
	bool Validate_PrimaryNodeExists(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData);

	/** Performs validation related to the offscreen nodes */
	bool Validate_OffscreenNodes(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData);

	/** Performs viewport validation */
	bool Validate_Viewports(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData);

	/** Makes sure the failover lists name existing cluster nodes */
	bool Validate_Failover(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData);

	/** Makes sure the primary node ports are in 1024-65535 and distinct */
	bool Validate_PrimaryNodePorts(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData);

	/** Makes sure the render and input sync policies are known types */
	bool Validate_SyncPolicies(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData);
};
