// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "IIdentifiableXRDevice.h" // for FXRDeviceId
#include "UObject/ObjectMacros.h"
#include "XRDeviceVisualizationComponent.generated.h"

#define UE_API XRBASE_API

class UMaterialInterface;
class UMotionControllerComponent;
class UStaticMesh;

/**
 * Visualizes the OpenXR controller mesh. Attach this component to a UMotionControllerComponent.
 *
 * By default fetches the controller model at runtime via XR_EXT_render_model so the displayed
 * mesh matches the physical device. On runtimes that do not advertise the extension, falls
 * back to the engine's hardcoded controller FBX table — the fallback is scheduled for
 * deprecation once render-model extension support is widespread across runtimes.
 */
UCLASS(MinimalAPI, Blueprintable, meta = (BlueprintSpawnableComponent), ClassGroup = MotionController)
class UXRDeviceVisualizationComponent : public UStaticMeshComponent
{
	GENERATED_UCLASS_BODY()

	/** Whether the visualization offered by this component is being used. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, BlueprintSetter = SetIsVisualizationActive, Category = "Visualization")
	bool bIsVisualizationActive;

	UFUNCTION(BlueprintSetter)
	UE_API void SetIsVisualizationActive(bool bNewVisualizationState);

	/** Picks how the visualization mesh is sourced:
	 *  - OpenXR Runtime:              runtime render-model via XR_EXT_render_model (recommended).
	 *  - Engine Assets (Deprecated):  bundled FBX table; scheduled for removal.
	 *  - Custom Mesh:                 use the CustomDisplayMesh below. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, BlueprintSetter = SetDisplayModelSource, Category = "Visualization")
	FName DisplayModelSource;

	// FName "Default" — runtime render-model. UI surfaces this as "OpenXR Runtime". An empty
	// DisplayModelSource selects the same path for back-compat with existing assets.
	static UE_API FName DefaultModelSourceId;
	// FName "Custom" — uses CustomDisplayMesh. UI label matches.
	static UE_API FName CustomModelSourceId;
	// FName "OpenXR" — bundled FBX path. UI surfaces this as "Engine Assets (Deprecated)".
	// Literal value MUST remain "OpenXR" for back-compat with existing saved assets.
	static UE_API FName OpenXRDeprecatedSourceId;

	UFUNCTION(BlueprintSetter)
	UE_API void SetDisplayModelSource(const FName NewDisplayModelSource);

	/** A mesh override that'll be displayed attached to this MotionController. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, BlueprintSetter = SetCustomDisplayMesh, Category = "Visualization")
	TObjectPtr<UStaticMesh> CustomDisplayMesh;

	UFUNCTION(BlueprintSetter)
	UE_API void SetCustomDisplayMesh(UStaticMesh* NewDisplayMesh);

	/** Material overrides for the specified display mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Visualization")
	TArray<TObjectPtr<UMaterialInterface>> DisplayMeshMaterialOverrides;

	/** Async load callback — only fires from the deprecated Engine Assets source path. */
	UE_DEPRECATED(5.9, "Async render-component loading is only used by the deprecated Engine Assets source. Switch DisplayModelSource to OpenXR Runtime (default) for the synchronous render-model path.")
	UE_API void OnDisplayModelLoaded(UPrimitiveComponent* DisplayComponent);

	/** Set by the parent MotionController once tracking kicks in. */
	bool bIsRenderingActive;

	/** Whether this component can be displayed, depending on whether the parent MotionController has activated its rendering. */
	UE_API bool CanDeviceBeDisplayed();

	FName MotionSource;

	enum class UE_DEPRECATED(5.9, "Async load state is only meaningful for the deprecated Engine Assets source path; the OpenXR Runtime path returns the mesh synchronously.") EModelLoadStatus : uint8
	{
		Unloaded,
		Pending,
		InProgress,
		Complete
	};
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	EModelLoadStatus DisplayModelLoadState = EModelLoadStatus::Unloaded;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	UE_DEPRECATED(5.9, "DisplayDeviceId tracks the asset system producing the current mesh on the deprecated Engine Assets path; unused by the OpenXR Runtime path.")
	FXRDeviceId DisplayDeviceId;

	UE_API void RefreshMesh();
	UE_API UMotionControllerComponent* FindParentMotionController();
	UE_API void SetMaterials(int32 MatCount);
	UE_API void OnRegister() override;
	UE_API void OnUnregister() override;
#if WITH_EDITOR
	UE_API void OnCloseVREditor();
#endif

public:

	UFUNCTION(BlueprintSetter, Category="MotionController")
	UE_API void SetIsRenderingActive(bool bRenderingIsActive);

private:
	UE_API void OnInteractionProfileChanged();

	bool bInteractionProfilePresent = false;

	// Latches the one-shot Warning emitted when DisplayModelSource selects the deprecated source.
	bool bWarnedDeprecatedSource = false;
};

#undef UE_API
