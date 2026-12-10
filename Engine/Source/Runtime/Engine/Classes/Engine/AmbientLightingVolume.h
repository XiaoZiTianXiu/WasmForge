// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "AmbientLightingVolume.generated.h"

class UAmbientLightingVolumeComponent;

/**
 *	Actor used to position a ambient lighting volume in the scene.
 */
UCLASS(showcategories = (Movement, Rendering, Transformation, DataLayers, WorldPartition, "Input|MouseInput", "Input|TouchInput"), ClassGroup = Lighting, hidecategories = (Info, Object, Input), MinimalAPI)
class AAmbientLightingVolume : public AInfo
{
	GENERATED_UCLASS_BODY()

private:
#if WITH_EDITOR
	virtual bool ActorTypeSupportsDataLayer() const override { return true; }
#endif

	/** Object used to visualize the ambient lighting volume */
	UPROPERTY(BlueprintReadOnly, VisibleAnywhere, Category = AmbientLighting, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAmbientLightingVolumeComponent> AmbientLightingVolume;

public:

	/** Returns AmbientLightingVolumeVolume subobject **/
	UAmbientLightingVolumeComponent* GetComponent() const { return AmbientLightingVolume; }

#if WITH_EDITOR
	//Allow AmbientLightingVolume instances to be spatially loaded (this flag enables the streaming UI properties), and UAmbientLightingVolumeComponent is a USceneComponent which should provide streaming bounds.
	virtual bool CanChangeIsSpatiallyLoadedFlag() const override { return true; }
#endif

};
