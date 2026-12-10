// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CompositeEditorSettingsTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "CompositeEditorLibrary.generated.h"

class AActor;
class ACompositeActor;
class ACompositeDepthMeshActor;
class ACompositeMeshActor;
class ACompositeSkySphereActor;
class UCompositeCleanPlateCaptureSession;
class ULevelSequence;
class UCompositeDepthMeshComponent;
class UCompositeLayerPlate;
class UCompositeLayerBase;
class UCompositePassBase;
class UCompositePassColorKeyer;
class UMaterialInterface;

/** Editable pass lists exposed by Composite layers. */
UENUM(BlueprintType)
enum class ECompositeEditorPassGroup : uint8
{
	/** Passes applied to the layer's composited output. */
	Layer,
	/** Passes applied to a plate layer's source media before compositing. */
	Media,
};

/**
 * Editor scripting helpers for authoring Composite setups.
 * Camera piloting is intentionally omitted to avoid duplicating engine functionality. Use
 * ULevelEditorSubsystem::PilotLevelActor, EjectPilotLevelActor, and SetExactCameraView instead.
 */
UCLASS()
class UCompositeEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Create a Composite actor through its editor actor factory, including its default layer stack. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API ACompositeActor* CreateDefaultCompositeActor();

	/**
	 * Register an actor as a plate composite mesh and apply the same material defaults used by the Composite panel.
	 *
	 * Material assignment respects the editor's Automatically Apply Material setting and configured material type.
	 * Existing registrations are left in place and refreshed.
	 *
	 * @return True when the actor is registered with the plate and material application succeeded or was skipped by the editor defaults.
	 * A failed material application leaves an existing registration intact and does not add a new one.
	 */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API bool AddCompositeMeshWithEditorDefaults(UCompositeLayerPlate* Plate, AActor* Actor);

	/** Apply the configured editor material default without changing plate membership. Useful for refreshing an existing registration. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API bool ApplyCompositeMeshMaterialWithEditorDefaults(UCompositeLayerPlate* Plate, AActor* Actor);

	/** Whether registering a composite mesh automatically applies the selected material preset. */
	UFUNCTION(BlueprintPure, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API bool GetAutoApplyCompositeMeshMaterial();

	/** Persist whether newly registered composite meshes receive the selected material preset. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API void SetAutoApplyCompositeMeshMaterial(bool bAutoApply);

	/** Get the material preset used when automatically applying a composite mesh material. */
	UFUNCTION(BlueprintPure, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API ECompositeMeshAppliedMaterialType GetCompositeMeshMaterialType();

	/** Persist the material preset used for subsequent composite mesh registrations. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API void SetCompositeMeshMaterialType(ECompositeMeshAppliedMaterialType MaterialType);

	/** Load the configured custom material synchronously, or return null if it is unset or cannot be loaded. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API UMaterialInterface* GetCustomCompositeMeshMaterial();

	/** Persist the custom material asset used by the CustomMaterial preset. Null clears it; non-asset materials are ignored. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API void SetCustomCompositeMeshMaterial(UMaterialInterface* Material);

	/** Get the names of columns hidden in the Composite mesh table. */
	UFUNCTION(BlueprintPure, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API TArray<FName> GetCompositeMeshHiddenColumns();

	/** Persist the names of columns hidden in the Composite mesh table. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API void SetCompositeMeshHiddenColumns(const TArray<FName>& HiddenColumns);

	/** Whether Composite panel selection is synchronized with level editor actor selection. */
	UFUNCTION(BlueprintPure, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API bool GetSyncActorSelection();

	/** Persist whether Composite panel selection is synchronized with level editor actor selection. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API void SetSyncActorSelection(bool bSyncSelection);

	/** Get the current composite mesh debug grid visibility mode. */
	UFUNCTION(BlueprintPure, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API ECompositeMeshVisualizationMode GetMeshVisualizationMode();

	/** Persist and apply the overlay mode. Returns false without changing settings if the mode is invalid or the editor world or MPC is unavailable. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor|Settings")
	static COMPOSITEEDITOR_API bool SetMeshVisualizationMode(ECompositeMeshVisualizationMode Mode);

	/** Create a camera-aligned Composite Mesh actor and register it with the plate using editor defaults. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API ACompositeMeshActor* CreateAndAddCompositeMeshActor(UCompositeLayerPlate* Plate);

	/** Create a Composite Depth Mesh actor and register it with the plate. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API ACompositeDepthMeshActor* CreateAndAddCompositeDepthMeshActor(UCompositeLayerPlate* Plate);

	/** Whether the assigned depth grid matches the component's requested resolution. */
	UFUNCTION(BlueprintPure, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API bool IsDepthGridMeshUpToDate(const UCompositeDepthMeshComponent* Component);

	/** Generate and assign the requested depth grid. Failure details are written to LogComposite. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API bool GenerateDepthGridMesh(UCompositeDepthMeshComponent* Component);

	/** Capture the keyer's current media frame into an unsaved session that can be saved or cancelled. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor|Clean Plate")
	static COMPOSITEEDITOR_API UCompositeCleanPlateCaptureSession* CaptureCleanPlate(UCompositePassColorKeyer* Keyer);

	/** Create a Composite Sky Sphere initialized with the plate's source texture. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API ACompositeSkySphereActor* CreateSkySphereForPlate(UCompositeLayerPlate* Plate);

	/** Add an instanced layer with transactional ownership and a unique display name. An index of -1 appends it. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API UCompositeLayerBase* AddLayer(
		ACompositeActor* CompositeActor,
		TSubclassOf<UCompositeLayerBase> LayerClass,
		int32 Index = -1);

	/** Duplicate a registered layer, including its configured passes, into an actor. Plate mesh assignments are cleared. An index of -1 appends it. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API UCompositeLayerBase* DuplicateLayer(
		ACompositeActor* DestinationActor, UCompositeLayerBase* SourceLayer, int32 Index = -1);

	/** Move a layer to a top-to-bottom stack index. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API bool MoveLayer(ACompositeActor* CompositeActor, UCompositeLayerBase* Layer, int32 NewIndex);

	/** Remove a layer and run its normal cleanup behavior. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API bool RemoveLayer(ACompositeActor* CompositeActor, UCompositeLayerBase* Layer);

	/** Remove several layers from one actor as a single edit. Layers not owned by the actor are skipped. Returns the number removed. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API int32 RemoveLayers(ACompositeActor* CompositeActor, const TArray<UCompositeLayerBase*>& Layers);

	/** Add a compatible instanced pass to a layer pass group. An index of -1 appends it. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API UCompositePassBase* AddPass(
		UCompositeLayerBase* Layer,
		TSubclassOf<UCompositePassBase> PassClass,
		ECompositeEditorPassGroup Group = ECompositeEditorPassGroup::Layer,
		int32 Index = -1);

	/** Duplicate a registered pass into a compatible layer pass group. An index of -1 appends it. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API UCompositePassBase* DuplicatePass(
		UCompositeLayerBase* DestinationLayer, UCompositePassBase* SourcePass,
		ECompositeEditorPassGroup Group = ECompositeEditorPassGroup::Layer, int32 Index = -1);

	/** Move a pass, optionally between a Plate's Layer and Media pass groups. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API bool MovePass(
		UCompositeLayerBase* Layer,
		UCompositePassBase* Pass,
		ECompositeEditorPassGroup NewGroup,
		int32 NewIndex);

	/** Remove a pass from its owning layer or Plate pass group. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor")
	static COMPOSITEEDITOR_API bool RemovePass(UCompositeLayerBase* Layer, UCompositePassBase* Pass);

	/**
	 * Bind an existing Composite actor, layer, or pass using Composite's parent schema.
	 * Sequence must be the focused sequence in an open Level Sequencer. Returns an invalid GUID if binding fails.
	 */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor|Sequencer")
	static COMPOSITEEDITOR_API FGuid BindCompositeObjectToOpenSequencer(ULevelSequence* Sequence, UObject* Object);

private:
	/** Allow clipboard paste to share the copy operation without exposing unregistered sources to scripting. */
	friend class SCompositePanelLayerTree;

	/**
	 * Copy a registered or clipboard layer. The caller owns the transaction.
	 * Copied plate mesh ownership is cleared unless bTransferPlateMeshes is set, which is only safe when the
	 * source plate no longer exists (a cut). Meshes still used by another plate in the actor are then rejected.
	 */
	static UCompositeLayerBase* CopyLayer(ACompositeActor& DestinationActor, UCompositeLayerBase& SourceLayer, int32 Index, bool bTransferPlateMeshes = false);

	/** Load the material selected by the editor defaults, or return null when automatic application is disabled. */
	static UMaterialInterface* ResolveDefaultCompositeMeshMaterial();
};
