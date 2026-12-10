// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "GameFramework/Actor.h"
#include "CompositeMediaProfileConsumer.h"

#include "CompositeSkySphereActor.generated.h"

#define UE_API COMPOSITE_API

class USkyLightComponent;
class UStaticMeshComponent;
class UTexture;

/**
 * Convenience actor providing image-based lighting from a plate texture.
 * Wraps an inverted sphere mesh and a real-time skylight. Assign Texture and
 * a sky sphere material with a "CompositeTexture" parameter to get image-
 * based lighting from footage.
 */
UCLASS(MinimalAPI)
class ACompositeSkySphereActor : public AActor, public ICompositeMediaProfileConsumer
{
	GENERATED_BODY()

public:
	UE_API ACompositeSkySphereActor(const FObjectInitializer& ObjectInitializer);
	UE_API ~ACompositeSkySphereActor();

	//~ Begin ICompositeMediaProfileConsumer interface
	UE_API virtual void GetActiveMediaProfileTextures(TArray<UTexture*>& OutTextures) const override;
	//~ End ICompositeMediaProfileConsumer interface

	//~ Begin AActor Interface
	UE_API virtual void OnConstruction(const FTransform& Transform) override;
	UE_API virtual void PostLoad() override;
	UE_API virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	//~ End AActor Interface

	/** Sets the sky sphere texture and immediately updates the material. */
	UFUNCTION(BlueprintSetter, Category = "Texture")
	UE_API void SetTexture(UTexture* InTexture);

	/** Returns the current sky sphere texture. */
	UFUNCTION(BlueprintGetter, Category = "Texture")
	UE_API UTexture* GetTexture() const { return Texture; }

	/** Get the texture parameter name. */
	UFUNCTION(BlueprintGetter)
	UE_API FName GetTextureParameterName() const { return TextureParameterName; }

	/** Set the texture parameter name and immediately update the material. */
	UFUNCTION(BlueprintSetter)
	UE_API void SetTextureParameterName(FName InValue);

	/** Name of the texture parameter in the sky sphere material to receive Texture. */
	UPROPERTY(EditAnywhere, BlueprintGetter = GetTextureParameterName, BlueprintSetter = SetTextureParameterName, Category = "Texture")
	FName TextureParameterName = TEXT("CompositeTexture");

#if WITH_EDITOR
	UE_API virtual void PreEditChange(FProperty* PropertyThatWillChange) override;
	UE_API virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;
	UE_API virtual void PostTransacted(const FTransactionObjectEvent& TransactionEvent) override;
#endif

private:
	friend class FCompositeSkySphereActorCustomization;

	/** Updates the sky sphere MID with the current Texture value. */
	void UpdateMaterial();

	/** Opens the active Media Profile source for the current Texture, closing any this actor previously opened first. */
	void TryOpenMediaProfileSource();

	/** Unregisters this actor as a consumer of any Media Profile source it previously opened. */
	void TryCloseMediaProfileSource();

	/** Texture to drive the sky sphere material's "CompositeTexture" parameter. */
	UPROPERTY(EditAnywhere, BlueprintGetter = GetTexture, BlueprintSetter = SetTexture, Category = "Texture",
		meta = (AllowPrivateAccess = "true", AllowedClasses = "/Script/Engine.Texture2D,/Script/Engine.Texture2DDynamic,/Script/Engine.TextureRenderTarget2D,/Script/MediaAssets.MediaTexture"))
	TObjectPtr<UTexture> Texture;

	/** Sky sphere mesh component. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Composite", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> SkySphereComponent;

	/** Real-time skylight that captures the sky sphere for IBL. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Composite", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USkyLightComponent> SkyLightComponent;
};

#undef UE_API
