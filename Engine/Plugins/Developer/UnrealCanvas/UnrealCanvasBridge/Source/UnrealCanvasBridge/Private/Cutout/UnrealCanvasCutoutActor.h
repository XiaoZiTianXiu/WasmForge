// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Cutout/UnrealCanvasCutoutTypes.h"
#include "UnrealCanvasCutoutActor.generated.h"

class USceneComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UTexture2D;

/**
 * A camera-facing RGBA billboard used as a spatial conditioning primitive for
 * image generation. The user places one or more cutouts in the editor viewport
 * (manually or via the SpawnCutoutFromPNG MCP tool), captures the view, and
 * feeds the image to a generator. A downstream pass replaces each cutout with
 * a generated mesh / gsplat at GetPivotTransform().
 *
 * The billboard yaws to face the active perspective viewport (editor) or the
 * Player 0 camera (PIE / runtime) without tilting — the plane stays vertical.
 *
 * Holds a TArray of FCutoutVariant so a single placed actor can swap between
 * poses / styles / material variants in-editor without re-spawning. The active
 * variant is selected by ActiveVariantIndex; SetActiveVariant() is the
 * runtime entry point.
 */
UCLASS(BlueprintType, Blueprintable, ClassGroup = (UnrealCanvas), meta = (DisplayName = "Unreal Canvas Cutout"))
class UNREALCANVASBRIDGE_API AUnrealCanvasCutoutActor : public AActor
{
	GENERATED_BODY()

public:
	AUnrealCanvasCutoutActor();

	/** RGBA variants displayed on the billboard. The variant at ActiveVariantIndex
	 *  is the one that renders. Add additional variants for alternate poses,
	 *  styles, or materials of the same conceptual object. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cutout")
	TArray<FCutoutVariant> Variants;

	/** Which Variants element is currently shown. Bounds-checked on set; reads
	 *  outside the valid range fall through to "show nothing". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cutout",
	          meta = (ClampMin = "0", ArrayClamp = "Variants"))
	int32 ActiveVariantIndex = 0;

	/** Emissive brightness multiplier pushed to the MID as the "Intensity"
	 *  scalar parameter. Keeps the Unlit cutout from blowing out relative to
	 *  scene luminance. ~0.3 reads as roughly scene-bright opaque. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cutout",
	          meta = (ClampMin = "0.0", ClampMax = "5.0", UIMin = "0.0", UIMax = "2.0"))
	float Intensity = 0.3f;

	/** Stable ID for actor <-> generated-asset correspondence. Serialized with
	 *  the level as an ordinary non-transient UPROPERTY so MCP callers can refer
	 *  to a specific cutout across editor sessions. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cutout")
	FGuid CutoutID;

	/** Switches which variant is displayed. Returns false if Index is out of
	 *  range — in that case the actor's state is unchanged. Pushes the new
	 *  variant's texture to the live MID immediately. */
	UFUNCTION(BlueprintCallable, Category = "Cutout")
	bool SetActiveVariant(int32 Index);

	/** Returns the currently displayed texture, or null if Variants is empty
	 *  or ActiveVariantIndex is out of range. */
	UFUNCTION(BlueprintCallable, Category = "Cutout")
	UTexture2D* GetActiveTexture() const;

	/** World-space anchor for the downstream replacement step. Currently just
	 *  returns the actor's transform (pivot = actor center). Exposed as its
	 *  own function so consumers (gen pipeline, MCP) don't depend on the
	 *  identity equivalence and we can introduce an offset later if needed. */
	UFUNCTION(BlueprintCallable, Category = "Cutout")
	FTransform GetPivotTransform() const;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }

	// Regenerate CutoutID after copy/paste, Alt-drag, Ctrl+D, or level
	// duplication so the duplicate is addressable independently of its source.
	// Without these the serialized GUID is copied verbatim and FindCutoutByID
	// returns the wrong actor for any MCP call that targets either copy.
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;

#if WITH_EDITOR
	virtual void PostEditImport() override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent) override;
#endif

private:
	// Bare root that takes the actor's yaw-only rotation from FaceCamera().
	// PlaneMesh hangs off this with its own fixed relative pitch+roll — that
	// keeps the plane vertical with the texture upright in camera view even
	// as the actor yaws.
	UPROPERTY()
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> PlaneMesh;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> CutoutMaterial;

	/** Base material asset path — must match the M_UnrealCanvasCutout asset shipped
	 *  with the plugin (under /UnrealCanvasBridge/Materials/). */
	static const FString CutoutMaterialPath;

	void FaceCamera();
	void UpdateMaterial();
};
