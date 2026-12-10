// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FastGeoSpotLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "SpotLightSceneProxy.h"
#include "SpotLightSceneProxyDesc.h"

const FFastGeoElementType FFastGeoSpotLightComponent::Type(&FFastGeoPointLightComponentBase::Type);

FFastGeoSpotLightComponent::FFastGeoSpotLightComponent(int32 InComponentIndex, FFastGeoElementType InType)
	: Super(InComponentIndex, InType)
{
}

#if WITH_EDITOR
void FFastGeoSpotLightComponent::InitializeFromComponent(UActorComponent* Component)
{
	Super::InitializeFromComponent(Component);

	USpotLightComponent* SpotLightComponent = CastChecked<USpotLightComponent>(Component);
	SceneProxyDesc = USpotLightComponent::BuildSceneProxyDesc(*SpotLightComponent);
	SceneProxyDesc.LightComponent = nullptr;
}
#endif

FLightSceneProxy* FFastGeoSpotLightComponent::CreateTypedSceneProxy()
{
	check(SceneProxyDesc.SceneInterface == GetScene());
	return new FSpotLightSceneProxy(SceneProxyDesc);
}