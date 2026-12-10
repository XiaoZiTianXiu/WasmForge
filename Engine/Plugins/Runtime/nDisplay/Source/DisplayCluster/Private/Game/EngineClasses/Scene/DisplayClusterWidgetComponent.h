// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/WidgetComponent.h"

#include "DisplayClusterWidgetComponent.generated.h"

/**
 * Extend the widget component to optimize when the widget is initialized and released.
 *
 * The component is transient so it is never saved, but it still has to transact over Multi-User.
 * It is a nested default subobject of UDisplayClusterLabelComponent, and Concert only restores (and brings back
 * after a local delete) the objects that were exported with a transaction. Without DisplayClusterMultiUserInclude,
 * a light card that Multi-User brings back keeps a reference to a garbage widget component.
 */
UCLASS(transient, NotBlueprintable, NotBlueprintType, meta=(DisplayClusterMultiUserInclude))
class UDisplayClusterWidgetComponent final : public UWidgetComponent
{
	GENERATED_BODY()
public:
	UDisplayClusterWidgetComponent();
	virtual ~UDisplayClusterWidgetComponent() override;

	void SetWidgetScale(float NewValue);
	float GetWidgetScale() const { return WidgetScale; }
private:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;

	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;

#if WITH_EDITOR
	void OnWorldCleanup(UWorld* InWorld, bool bSessionEnded, bool bCleanupResources);
#endif

private:
	float WidgetScale = 1.f;
};
