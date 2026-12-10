// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorViewportClient.h"
#include "HitProxies.h"
#include "BaseBehaviors/MouseHoverBehavior.h"
#include "ViewportInteractions/ViewportClickInteraction.h"
#include "LevelViewportClickSelection.generated.h"

#define UE_API LEVELEDITOR_API

/**
 * Left-mouse click in level editor viewport, for elements selection
 */
UCLASS(MinimalAPI)
class ULevelViewportClickSelection : public UViewportClickInteraction, public IHoverBehaviorTarget
{
	GENERATED_BODY()

public:
	UE_API ULevelViewportClickSelection();

	UE_API virtual void OnClickDown(const FInputDeviceRay& InClickPos) override;

	UE_API virtual FInputRayHit BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos) override;
	UE_API virtual void OnBeginHover(const FInputDeviceRay& DevicePos) override;
	UE_API virtual bool OnUpdateHover(const FInputDeviceRay& DevicePos) override;
	UE_API virtual void OnEndHover() override;

protected:
	UE_API virtual void BuildBehaviors() override;
	UE_API virtual void ProcessClick_Internal(const FViewportClick& InViewportClick, HHitProxy* InHitProxy, FSceneView& View) override;

private:
	TOptional<FVector2d> LastPosition;
	TOptional<bool> LastResult;

	// Holds no reference to the proxy. A held reference keeps the proxy in the global hit proxy array after the
	// viewport's hit proxy map releases it, and code that iterates GetAllHitProxies() then reads a dangling Actor;
	// reporting the proxy's objects to GC instead keeps the hovered actor's world from unloading.
	// The id can resolve to null, or to a newer proxy that reused the index.
	FHitProxyId LastProxyId;
};

/**
 * Right-mouse click in level editor viewport, for selecting + summoning context menu
 */
UCLASS(MinimalAPI)
class ULevelViewportClickContextMenu : public ULevelViewportClickSelection
{
	GENERATED_BODY()

public:
	UE_API ULevelViewportClickContextMenu();
	
protected:
	UE_API virtual void BuildBehaviors() override;
};

/**
 * Set the pivot based on click, for various meta-interactions
 */
UCLASS(MinimalAPI)
class ULevelViewportSetPivot : public ULevelViewportClickSelection
{
	GENERATED_BODY()

public:
	UE_API ULevelViewportSetPivot();
	
protected:
	UE_API virtual void BuildBehaviors() override;
	
	UE_API virtual void ProcessClick_Internal(const FViewportClick& InViewportClick, HHitProxy* InHitProxy, FSceneView& View) override;
};

UCLASS(MinimalAPI)
class ULevelViewportDoubleClickBehavior : public UViewportClickBehavior
{
	GENERATED_BODY()

protected:
	UE_API virtual TOptional<FInputCapturePriority> GetCapturePriority(UE::Editor::ViewportInteractions::EInputStage Stage, const FInputDeviceState& InputState) const;
};

/**
 * Left-mouse double click
 */
UCLASS(MinimalAPI)
class ULevelViewportDoubleClick : public ULevelViewportClickSelection
{
	GENERATED_BODY()

public:
	UE_API ULevelViewportDoubleClick();

protected:
	UE_API virtual void BuildBehaviors() override; 
};

#undef UE_API
