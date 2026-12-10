// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AssetEditorModeManager.h"

#include "IPersonaEditorModeManager.generated.h"

#define UE_API PERSONA_API

UINTERFACE(MinimalAPI)
class UPersonaManagerContext : public UInterface
{
	GENERATED_BODY()
};

/** Persona-specific extensions to the asset editor mode manager */
class IPersonaManagerContext
{
	GENERATED_BODY()
public:
	/** 
	 * Get a camera target for when the user focuses the viewport
	 * @param OutTarget		The target object bounds
	 * @return true if the location is valid
	 */
	virtual bool GetCameraTarget(FSphere& OutTarget) const = 0;

	/** 
	 * Get debug info for any editor modes that are active
	 * @param	OutDebugText	The text to draw
	 */
	virtual void GetOnScreenDebugInfo(TArray<FText>& OutDebugText) const = 0;
};

class FPendingWidgetFocus;
class IPersonaEditorModeManager;
class SWidget;

UCLASS(MinimalAPI)
class UPersonaEditorModeManagerContext : public UObject, public IPersonaManagerContext
{
	GENERATED_BODY()
public:
	// Only for use by FAnimationViewportClient::GetPersonaModeManager for compatibility
	UE_API IPersonaEditorModeManager* GetPersonaEditorModeManager() const;
	UE_API virtual bool GetCameraTarget(FSphere& OutTarget) const override;
	UE_API virtual void GetOnScreenDebugInfo(TArray<FText>& OutDebugText) const override;

	/** Let the hovered viewport take the keyboard focus on the next key press. Off until an editor mode asks for it. */
	UE_API void EnablePendingFocusInViewport(bool bInEnable);

	/** Make the hovered viewport the pending focus, taken on the next key press. Call from an editor mode's MouseEnter. */
	UE_API void SetPendingFocusInViewport() const;

	/** Drop the focus left pending by SetPendingFocusInViewport. Call from an editor mode's MouseLeave. */
	UE_API void ResetPendingFocusInViewport() const;

private:
	/** Content widget of the hovered viewport, falling back to the focused one. */
	TSharedPtr<SWidget> GetViewportFocusWidget() const;

	IPersonaEditorModeManager* ModeManager = nullptr;
	TSharedPtr<FPendingWidgetFocus> PendingViewportFocus;
	static UPersonaEditorModeManagerContext* CreateFor(IPersonaEditorModeManager* InModeManager)
	{
		UPersonaEditorModeManagerContext* NewPersonaContext = NewObject<UPersonaEditorModeManagerContext>();
		NewPersonaContext->ModeManager = InModeManager;
		return NewPersonaContext;
	}
	friend IPersonaEditorModeManager;
};

class IPersonaEditorModeManager : public FAssetEditorModeManager, public IPersonaManagerContext
{
public:
	IPersonaEditorModeManager();
	virtual ~IPersonaEditorModeManager() override;
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual UTypedElementSelectionSet* GetEditorSelectionSet() const override;

private:
	TObjectPtr<UPersonaEditorModeManagerContext> PersonaModeManagerContext{UPersonaEditorModeManagerContext::CreateFor(this)};
	TObjectPtr<UTypedElementSelectionSet> SelectionSet;
};

#undef UE_API
