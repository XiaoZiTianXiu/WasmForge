// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Animation/AnimSequenceTransformProviderData.h"
#include "AnimSequenceTransformProviderBuilder.generated.h"

class UAnimSequence;
class UInstancedSkinnedMeshComponent;
class UMirrorDataTable;
class USkinnedAsset;
class FSkeletalMeshRenderData;

/**
 * Builds an ASTP instance in code or Blueprint without authoring a data asset. Every sequence is
 * added through the same sequence allocator used by the public instance API, so bounds are always
 * resolved by the provider rather than supplied by the caller.
 *
 * Invariants the builder guarantees, so nothing downstream has to re-check them:
 *  - the provider has a skinned asset and at least one sequence
 *  - layer 0 always exists
 *  - every sequence has a valid mesh and is added to the instance
 *
 * Blend spaces are copied and validated against the builder's declared sequence slots.
 */
UCLASS(BlueprintType, MinimalAPI)
class UAnimSequenceTransformProviderBuilder : public UObject
{
	GENERATED_BODY()

public:
	/** Starts a provider targeting a skinned asset. */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence", meta = (DisplayName = "Make Anim Sequence Transform Provider Builder"))
	static ENGINE_API UAnimSequenceTransformProviderBuilder* MakeBuilder(USkinnedAsset* SkinnedAsset);

	/**
	 * Copies an authored provider so Build produces an equivalent instance with no parent, meaning
	 * every sequence is allocated at runtime and has its bounds requested rather than inherited.
	 * Blend spaces are copied and validated against the builder's declared sequence slots.
	 */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence", meta = (DisplayName = "Make Anim Sequence Transform Provider Builder From Provider"))
	static ENGINE_API UAnimSequenceTransformProviderBuilder* MakeBuilderFromProvider(UAnimSequenceTransformProviderData* ProviderData);

	/** Appends a layer. Layer 0 is added automatically if none is supplied. */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API int32 AddLayer(const FAnimSequenceTransformProviderLayer& Layer);

	/** Appends a sequence and returns its declaration index. Duplicate assets are preserved. */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API int32 AddSequence(const FAnimSequenceTransformProviderSequence& Sequence);

	/** Adds a blend space whose samples must resolve to declaration sequence slots. */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API int32 AddBlendSpace(const FAnimSequenceTransformProviderBlendSpace& BlendSpace);

	/** Sets the mirror table used by mirrored sequence entries. */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API void SetMirrorDataTable(UMirrorDataTable* InMirrorDataTable);

	/** Enables pose mirroring on the built provider. */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API void SetEnablePoseMirroring(bool bEnable);

	/** Enables game-thread playback tracking on the built provider. */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API void SetEnableBlendTracking(bool bEnable);

	// Makes the built instance compute root motion (see UAnimSequenceTransformProviderDataInstance::PrepareRootMotion).
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API void SetEnableRootMotion(bool bEnable);

	/** Enables per-frame dynamic instance bounds in GPU Scene. */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API void SetBoundsQuality(EAnimSequenceBoundsQuality InQuality);

	/**
	 * Reports whether the current contents would build. Bone limits depend on the owner (socket bones, Nanite), so
	 * without one they are checked without socket bones across every LOD; Build checks the owner's settings instead.
	 */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API bool Validate(TArray<FText>& OutErrors) const;

	/** Validates and produces a transient instance. The owner must be an ISKM using TargetSkinnedAsset. */
	UFUNCTION(BlueprintCallable, Category = "TransformProviders|AnimSequence")
	ENGINE_API UAnimSequenceTransformProviderDataInstance* Build(UInstancedSkinnedMeshComponent* Owner, TArray<FText>& OutErrors);

private:
	int32 FindSequence(const UAnimSequence* Sequence, bool bMirrored) const;
	void ValidateBlendSpaces(TArray<FText>& OutErrors) const;
	void ValidateContents(TArray<FText>& OutErrors) const;
	void ValidateBoneLimits(const FSkeletalMeshRenderData& RenderData, int32 MinLODIndex, int32 EndLODIndex, bool bIncludeSocketBones, TArray<FText>& OutErrors) const;
	bool ValidateOwnerBoneLimits(const UInstancedSkinnedMeshComponent& Owner, TArray<FText>& OutErrors) const;

	UPROPERTY(Transient)
	TObjectPtr<USkinnedAsset> TargetSkinnedAsset;

	UPROPERTY(Transient)
	TArray<FAnimSequenceTransformProviderSequence> PendingSequences;

	UPROPERTY(Transient)
	TArray<FAnimSequenceTransformProviderLayer> PendingLayers;

	UPROPERTY(Transient)
	TArray<FAnimSequenceTransformProviderBlendSpace> PendingBlendSpaces;

	UPROPERTY(Transient)
	TObjectPtr<UMirrorDataTable> MirrorDataTable;

	bool bEnablePoseMirroring = false;
	bool bEnableBlendTracking = false;
	bool bEnableRootMotion = false;
	EAnimSequenceBoundsQuality BoundsQuality = EAnimSequenceBoundsQuality::PerSequence;
};
