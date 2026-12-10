// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/ContainersFwd.h"
#include "UObject/Object.h"

#include "Passes/CompositeCorePassProxy.h"

#include "CompositePassBase.generated.h"

#define UE_API COMPOSITE_API

class UCompositeLayerBase;

/** Context used while traversing passes and layers to collect frame proxies. */
struct FCompositeTraversalContext
{
	/** Flag to indicate solo pass */
	bool bIsSolo = false;

	/**
	 * Deprecated: true until a layer produces a render proxy for the current post-processing location.
	 * Use GetProxy's InputDecl for the previous composite output instead.
	 */
	UE_DEPRECATED(5.9, "Use the InputDecl supplied to GetProxy instead of inferring the accumulated input from traversal state.")
	bool bIsFirstPass = true;

	/**
	 * Flag to indicate that a layer is dependent on scene textures or other per-location inputs (eye adaptation).
	 * Scene-independent intermediate work can be shared between post-processing locations.
	 * Final scene-color conversion imposes a separate sharing boundary, even without scene textures.
	 */
	bool bNeedsSceneTextures = false;

	/** Set while traversing a pre-processing subgraph, whose passes run before the main render. */
	bool bIsPreprocessing = false;

	/** Depth preprocessing treats texels as data, not scene color. Only explicitly compatible passes may run. */
	bool bIsDepthProcessing = false;

	/** Numeric output precision for all passes in a depth stack (including intermediate textures). */
	EPixelFormat DepthOutputFormat = PF_FloatRGBA;

	/**
	 * The Composite camera whose lens calibration drives preprocessing distortion (color and depth). Preprocessing runs
	 * once per frame on whichever view renders first, so never substitute that viewport's camera.
	 */
	TOptional<uint32> SourceCameraActorId;

	/**
	 * Whether traversal builds pre-processing subgraphs, recorded into PreprocessingPasses below. Cleared by
	 * ResetForAdditionalLocation since those passes only run once per frame; layers then reuse their cached
	 * output from PreprocessedLayerOutputs instead.
	 */
	bool bCollectPreprocessingPasses = true;

	/**
	 * A post-processing pass writes an external target. Conservatively rebuild the full stack at each location:
	 * other passes may read or overwrite that target, so neither cached reads nor skipped writes are safe.
	 * Accumulates across the entire traversal and survives ResetForAdditionalLocation.
	 */
	bool bHasPostProcessingExternalWrites = false;

	/** Array of passes applied at the start of rendering. */
	TSortedMap<UE::CompositeCore::ResourceId, TArray<const FCompositeCorePassProxy*>> PreprocessingPasses;

	/** Pre-processing output cached for plate layers with a valid texture during their collecting registration. */
	TMap<TWeakObjectPtr<const UCompositeLayerBase>, UE::CompositeCore::ResourceId> PreprocessedLayerOutputs;

	/**
	 * Location-independent layer pass chains built during the collecting registration. Additional locations reuse
	 * these proxies, so the per-frame output cache serves them instead of running the passes again.
	 */
	TMap<TWeakObjectPtr<const UCompositeLayerBase>, UE::CompositeCore::FPassInputDecl> SharedLayerPassOutputs;

	/**
	 * Resets the per-location flags before re-registering layers for an additional post-processing location.
	 * Accumulated state (pre-processing passes, cached layer outputs, external textures) must survive re-registration.
	 */
	void ResetForAdditionalLocation()
	{
		// Maintain the deprecated helper's behavior for external layer subclasses.
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		bIsFirstPass = true;
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
		bNeedsSceneTextures = false;
		bCollectPreprocessingPasses = false;
	}

	/**
	* Find or create an external texture resource.
	*
	* @return ResourceId Texture resource identifier
	*/
	UE::CompositeCore::ResourceId FindOrCreateExternalTexture(TWeakObjectPtr<UTexture> InTexture, UE::CompositeCore::FResourceMetadata InMetadata);

	/** Get external textures. */
	const TArray<UE::CompositeCore::FExternalTexture>& GetExternalTextures() const;

private:
	/** List of external textures */
	TArray<UE::CompositeCore::FExternalTexture> ExternalTextures;
};

/**
 * Base class for a composite pass: a render-thread operation applied to a layer's input.
 * Subclasses spawn a per-frame render proxy via GetProxy() that runs on the GPU.
 */
UCLASS(MinimalAPI, Abstract, EditInlineNew)
class UCompositePassBase : public UObject
{
	GENERATED_BODY()

public:
	/** Constructor. */
	UE_API UCompositePassBase(const FObjectInitializer& ObjectInitializer);
	
	/** Destructor. */
	UE_API virtual ~UCompositePassBase();

#if WITH_EDITOR
	UE_API virtual bool CanEditChange(const FProperty* InProperty) const;
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** Override to return a render-thread proxy for this pass. InputDecl is the input image this ordinary pass transforms. Proxy objects should be allocated from the provided allocator. Only called when GetIsActive() returns true. */
	UE_API virtual FCompositeCorePassProxy* GetProxy(const UE::CompositeCore::FPassInputDecl& InputDecl, FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator) const { return nullptr; }

	/** Get the enabled state. */
	UFUNCTION(BlueprintGetter)
	UE_API virtual bool GetIsEnabled() const;

	/** Set the enabled state. */
	UFUNCTION(BlueprintSetter, CallInEditor)
	UE_API virtual void SetIsEnabled(bool bInEnabled);

	/** Returns true if the pass should participate in rendering this frame. Checked before GetProxy() is called. */
	virtual bool GetIsActive() const { return GetIsEnabled(); }

	/**
	 * Opt in to depth mesh preprocessing. Implementations must preserve numeric depth channels and run before
	 * scene rendering, without requiring a layer/Composite actor in their UObject outer chain.
	 * This is a class capability, queried on the CDO by the editor and checked again during traversal.
	 */
	virtual bool SupportsDepthProcessing() const { return false; }

#if WITH_EDITOR
	/** Gets the display name of the pass */
	FString GetDisplayName() const { return DisplayName; }

	/** Sets the display name of the pass */
	void SetDisplayName(const FString& InDisplayName) { DisplayName = InDisplayName; }

	/** Generates a unique display name by appending a number if siblings share the same base type name. First instance stays clean; duplicates start at 2. */
	template<typename T>
	static FString MakeUniqueDisplayName(const FString& BaseName, TArrayView<TObjectPtr<T>> Siblings, const UCompositePassBase* Exclude)
	{
		static_assert(std::is_base_of_v<UCompositePassBase, T>, "T must derive from UCompositePassBase");
		
		int32 MatchCount = 0;
		for (const TObjectPtr<T>& Sibling : Siblings)
		{
			if (Sibling && Sibling != Exclude && Sibling->GetClass()->GetDisplayNameText().ToString() == BaseName)
			{
				++MatchCount;
			}
		}
		
		if (MatchCount == 0)
		{
			return BaseName;
		}

		return FString::Printf(TEXT("%s %d"), *BaseName, MatchCount + 1);
	}
#endif
	
protected:
	/** Whether or not the pass is active. */
	UPROPERTY(EditAnywhere, BlueprintGetter = GetIsEnabled, BlueprintSetter = SetIsEnabled, Interp, Category = "Composite", meta = (DisplayPriority = "1"))
	bool bIsEnabled = true;

#if WITH_EDITORONLY_DATA
	/** The display name of the pass */
	UPROPERTY(EditAnywhere, Category = "Composite", meta = (DisplayName="Name", DisplayPriority = "0"))
	FString DisplayName;
#endif

	friend class FCompositePassBaseCustomization;
};

#undef UE_API
