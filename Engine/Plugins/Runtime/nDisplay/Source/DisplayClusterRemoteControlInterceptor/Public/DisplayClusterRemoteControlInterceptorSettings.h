// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"

#include "DisplayClusterRemoteControlInterceptorSettings.generated.h"

/**
 * How nDisplay render nodes replicate Remote Control commands (Project Settings > Plugins > nDisplay Remote Control
 * Interception). In a cluster session, a node that receives a Remote Control command holds it back and replicates it as a
 * cluster event, so that every node applies it on the same frame.
 * Nodes read these settings when they start (from the project's DefaultEngine.ini), so changes apply to nodes launched
 * afterwards. Overrides on a node: the read-only console variable nDisplay.RemoteControlInterceptor.PrimaryOnly (0/1, set
 * in an ini or on the command line) replaces bInterceptOnPrimaryOnly, and -ClusterForceApplyResponse forces
 * bForceApplyResponse on.
 */
UCLASS(config = Engine, defaultconfig, BlueprintType, meta = (DisplayName = "nDisplay Remote Control Interception"))
class DISPLAYCLUSTERREMOTECONTROLINTERCEPTOR_API UDisplayClusterRemoteControlInterceptorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDisplayClusterRemoteControlInterceptorSettings();

	/** True: only the primary node replicates the commands it receives; commands sent to other nodes are dropped.
	 *  False: every node replicates the commands it receives. */
	UPROPERTY(config, EditAnywhere, Category = "Interception")
	bool bInterceptOnPrimaryOnly = true;

	/** Also apply each command right away on the node that received it, instead of only when its cluster event arrives.
	 *  That node then applies it one or more frames before the others. */
	UPROPERTY(config, EditAnywhere, Category = "Interception")
	bool bForceApplyResponse = false;

	/** The bInterceptOnPrimaryOnly value a node starting now uses: the setting, or the
	 *  nDisplay.RemoteControlInterceptor.PrimaryOnly console variable if it was set (ini or command line). */
	UFUNCTION(meta = (PythonCallable))
	static bool GetEffectiveInterceptOnPrimaryOnly();

	/** The bForceApplyResponse value a node starting now uses: the setting, or true if the command line has
	 *  -ClusterForceApplyResponse. */
	UFUNCTION(meta = (PythonCallable))
	static bool GetEffectiveForceApplyResponse();

#if WITH_EDITOR
	//~ Begin UObject interface
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject interface
#endif
};
