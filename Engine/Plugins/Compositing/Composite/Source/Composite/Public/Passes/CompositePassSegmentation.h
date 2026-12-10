// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// The category taxonomy (names and IDs) is derived from the COCO dataset annotations
// (Common Objects in Context, https://cocodataset.org), licensed under CC BY 4.0
// (https://creativecommons.org/licenses/by/4.0/). Attribution: © COCO Consortium.
// Enum values are model logit indices using sparse COCO category IDs; gaps are intentional.
// Expected ONNX outputs: dets [1, N, 4], labels [1, N, NumClasses], masks [1, N, MaskH, MaskW].

#pragma once

#include "CoreMinimal.h"
#include "Passes/CompositePassBase.h"

#include "CompositePassSegmentation.generated.h"

class UNNEModelData;

namespace UE::NNE
{
	class IModelInstanceRDG;
}

namespace UE::Composite
{
	/**
	 * Model instance shared by the pass and its render proxies.
	 * The ORT runtime requires SetInputTensorShapes and EnqueueRDG on the same thread, so input shapes
	 * are set lazily on the render thread before the first enqueue.
	 */
	struct FSegmentationModelState
	{
		TSharedPtr<UE::NNE::IModelInstanceRDG, ESPMode::ThreadSafe> Instance;

		/** Render thread only. */
		bool bInputShapesSet = false;
		bool bInputShapesFailed = false;
	};
}

#define UE_API COMPOSITE_API

/** Object categories recognized by the COCO model. */
UENUM(BlueprintType)
enum class ECompositeSegClass : uint8
{
	// COCO index 0 is unused; kept only to satisfy the required zero-valued entry and hidden from the picker.
	None            = 0 UMETA(Hidden),
	Person          = 1,
	Bicycle         = 2,
	Car             = 3,
	Motorcycle      = 4,
	Airplane        = 5,
	Bus             = 6,
	Train           = 7,
	Truck           = 8,
	Boat            = 9,
	TrafficLight    = 10 UMETA(DisplayName = "Traffic Light"),
	FireHydrant     = 11 UMETA(DisplayName = "Fire Hydrant"),
	StopSign        = 13 UMETA(DisplayName = "Stop Sign"),
	ParkingMeter    = 14 UMETA(DisplayName = "Parking Meter"),
	Bench           = 15,
	Bird            = 16,
	Cat             = 17,
	Dog             = 18,
	Horse           = 19,
	Sheep           = 20,
	Cow             = 21,
	Elephant        = 22,
	Bear            = 23,
	Zebra           = 24,
	Giraffe         = 25,
	Backpack        = 27,
	Umbrella        = 28,
	Handbag         = 31,
	Tie             = 32,
	Suitcase        = 33,
	Frisbee         = 34,
	Skis            = 35,
	Snowboard       = 36,
	SportsBall      = 37 UMETA(DisplayName = "Sports Ball"),
	Kite            = 38,
	BaseballBat     = 39 UMETA(DisplayName = "Baseball Bat"),
	BaseballGlove   = 40 UMETA(DisplayName = "Baseball Glove"),
	Skateboard      = 41,
	Surfboard       = 42,
	TennisRacket    = 43 UMETA(DisplayName = "Tennis Racket"),
	Bottle          = 44,
	WineGlass       = 46 UMETA(DisplayName = "Wine Glass"),
	Cup             = 47,
	Fork            = 48,
	Knife           = 49,
	Spoon           = 50,
	Bowl            = 51,
	Banana          = 52,
	Apple           = 53,
	Sandwich        = 54,
	Orange          = 55,
	Broccoli        = 56,
	Carrot          = 57,
	HotDog          = 58 UMETA(DisplayName = "Hot Dog"),
	Pizza           = 59,
	Donut           = 60,
	Cake            = 61,
	Chair           = 62,
	Couch           = 63,
	PottedPlant     = 64 UMETA(DisplayName = "Potted Plant"),
	Bed             = 65,
	DiningTable     = 67 UMETA(DisplayName = "Dining Table"),
	Toilet          = 70,
	Television      = 72 UMETA(DisplayName = "TV"),
	Laptop          = 73,
	Mouse           = 74,
	Remote          = 75,
	Keyboard        = 76,
	CellPhone       = 77 UMETA(DisplayName = "Cell Phone"),
	Microwave       = 78,
	Oven            = 79,
	Toaster         = 80,
	Sink            = 81,
	Refrigerator    = 82,
	Book            = 84,
	Clock           = 85,
	Vase            = 86,
	Scissors        = 87,
	TeddyBear       = 88 UMETA(DisplayName = "Teddy Bear"),
	HairDrier       = 89 UMETA(DisplayName = "Hair Drier"),
	Toothbrush      = 90,
};

/** Settings for the RF-DETR segmentation model contract. */
USTRUCT(BlueprintType)
struct FCompositeRFDETRSegmentationSettings
{
	GENERATED_BODY()

	/** Minimum confidence needed to include a detected object. Increase to reject uncertain detections. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite",
		meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	float ConfidenceThreshold = 0.5f;

	/** Controls which pixels are kept within detected objects. Increase to shrink the mask; decrease to expand it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "Composite",
		meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	float MaskThreshold = 0.5f;

	/** Keep objects in any of the 80 Common Objects in Context (COCO) categories. Defaults to Person. Selecting none skips the pass. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite")
	TSet<ECompositeSegClass> TargetClasses = { ECompositeSegClass::Person };
};

/**
 * Keeps selected object categories and makes the rest transparent, replacing the input alpha.
 * Requires an RF-DETR segmentation model.
 *
 * For plates with composite meshes, add this to Media Passes and place Plate below Main Render
 * to preserve the mask in the final composite.
 *
 * This integration is not affiliated with, endorsed by, or sponsored by Roboflow;
 * "RF-DETR" is used only as a descriptive reference.
 */
UCLASS(MinimalAPI, BlueprintType, Blueprintable, EditInlineNew,
	CollapseCategories, meta = (DisplayName = "Segmentation"))
class UCompositePassSegmentation : public UCompositePassBase
{
	GENERATED_BODY()

public:
	UE_API UCompositePassSegmentation(const FObjectInitializer& ObjectInitializer);
	UE_API ~UCompositePassSegmentation();

	UE_API virtual bool GetIsActive() const override;
	UE_API virtual FCompositeCorePassProxy* GetProxy(
		const UE::CompositeCore::FPassInputDecl& InputDecl,
		FCompositeTraversalContext& InContext,
		FSceneRenderingBulkObjectAllocator& InFrameAllocator) const override;

#if WITH_EDITOR
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

public:
	/**
	 * RF-DETR segmentation model imported in ONNX format. Supply your own Apache-2.0 RF-DETR segmentation model
	 * (Nano through 2XL); none is included. The DirectML runtime requires Windows with DirectX 12.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", meta = (DisplayName = "Model Data"))
	TObjectPtr<UNNEModelData> ModelData;

	/** RF-DETR confidence, mask, and target-class settings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", meta = (DisplayName = "RF-DETR Model Settings"))
	FCompositeRFDETRSegmentationSettings RFDETRSettings;

	/** Makes selected objects transparent and keeps the background instead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay)
	bool bInvertMask = false;

	/**
	 * Enable if the input RGB is already multiplied by alpha, such as after a keying pass.
	 * Disable for straight alpha. The output RGB is always multiplied by the new alpha.
	 * Expects linear premultiplication; convert display-space fills (such as Ultimatte) with a Masking pass first.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay)
	bool bInputIsPremultiplied = true;

private:
	friend class FCompositeSegmentationModelCacheTest;

	/** Lazily created NNE model state, persists across frames and is shared with render proxies. */
	mutable TSharedPtr<UE::Composite::FSegmentationModelState, ESPMode::ThreadSafe> ModelState;

	/** Asset used by the cached instance or failed creation attempt. */
	mutable TWeakObjectPtr<UNNEModelData> CachedModelData;

	/** File ID of the cached asset; changes when the asset's model data is reinitialized in place. */
	mutable FGuid CachedModelFileId;

	/** Target runtimes of the cached asset, which can be edited without changing its file ID. */
	mutable TArray<FString> CachedTargetRuntimes;

	/** Cached failure flag to avoid retrying every frame. Reset on ModelData change. */
	mutable bool bModelCreationFailed = false;

	/** Model dimensions cached from NNE tensor descriptors. */
	mutable uint32 CachedModelWidth = 0;
	mutable uint32 CachedModelHeight = 0;
	mutable uint32 CachedNumQueries = 0;
	mutable uint32 CachedNumClasses = 0;
	mutable uint32 CachedMaskH = 0;
	mutable uint32 CachedMaskW = 0;

	/** Creates ModelInstance from ModelData. Sets bModelCreationFailed on failure. */
	bool TryCreateModelInstance() const;

	/** Invalidates successful and failed model creation when the asset or its data changes through any write path. */
	void UpdateModelDataCache() const;
	void ResetModelInstance() const;

	/** Resolves the selected classes to sorted model logit indices within the cached class count. */
	TArray<uint32> ResolveTargetClassIndices(bool bLogInvalid) const;
};

#undef UE_API
