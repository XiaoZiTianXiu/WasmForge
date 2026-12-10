// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FastGeoRectLightComponent.h"
#include "Components/RectLightComponent.h"
#include "RectLightSceneProxy.h"
#include "RectLightSceneProxyDesc.h"
#include "SceneInterface.h"

const FFastGeoElementType FFastGeoRectLightComponent::Type(&FFastGeoLocalLightComponent::Type);

FFastGeoRectLightComponent::FFastGeoRectLightComponent(int32 InComponentIndex, FFastGeoElementType InType)
	: Super(InComponentIndex, InType)
{
}

#if WITH_EDITOR
void FFastGeoRectLightComponent::InitializeFromComponent(UActorComponent* Component)
{
	Super::InitializeFromComponent(Component);

	URectLightComponent* RectLightComponent = CastChecked<URectLightComponent>(Component);
	SceneProxyDesc = URectLightComponent::BuildSceneProxyDesc(*RectLightComponent);
	SceneProxyDesc.LightComponent = nullptr;
}
#endif

FLightSceneProxy* FFastGeoRectLightComponent::CreateTypedSceneProxy()
{
	check(SceneProxyDesc.SceneInterface == GetScene());
	return new FRectLightSceneProxy(SceneProxyDesc);
}