// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGContext.h"
#include "PCGSettings.h"
#include "Elements/PCGTimeSlicedElementBase.h"

#include "PCGFindClosestPointOnSpline.generated.h"

class FPCGMetadataAttributeBase;
class UPCGBasePointData;
class UPCGSplineData;

/**
 * For each point of the input Point data, find the closest point on the input Spline.
 * The output is a duplicate of the input points (keeping all their original properties and attributes),
 * augmented with three attributes describing the closest point on the spline: its input key, its alpha
 * (progression along the spline, normalized to [0, 1]) and its world location.
 * Optionally, the spline's attributes can be copied onto each point, interpolated at the closest input key.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural))
class UPCGFindClosestPointOnSplineSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
	//~Begin UPCGSettings interface
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("FindClosestPointOnSpline")); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGFindClosestPointOnSplineElement", "NodeTitle", "Find Closest Point On Spline"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGFindClosestPointOnSplineElement", "NodeTooltip", "For each input point, find the closest point on the spline and output its input key, alpha and location."); }
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Spatial; }
#endif

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
	//~End UPCGSettings interface

public:
	/** Name of the attribute that will hold the spline input key of the closest point. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	FName InputKeyAttributeName = TEXT("InputKey");

	/** Name of the attribute that will hold the alpha (progression along the spline, in [0, 1]) of the closest point. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	FName AlphaAttributeName = TEXT("Alpha");

	/** Name of the attribute that will hold the world location of the closest point. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	FName LocationAttributeName = TEXT("Location");

	/** If enabled, the spline's attributes are copied onto each point, interpolated along the spline at the closest input key. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	bool bCopyAttributesFromSpline = false;
};

namespace PCGFindClosestPointOnSplineElement
{
	/** Per-iteration (one per input Point data) time-slice state. */
	struct FIterationState
	{
		const UPCGBasePointData* InputPointData = nullptr;
		const UPCGSplineData* SplineData = nullptr;
		UPCGBasePointData* OutputData = nullptr;

		// Attributes pre-created on the output, filled during execution.
		FPCGMetadataAttributeBase* InputKeyAttribute = nullptr;
		FPCGMetadataAttributeBase* AlphaAttribute = nullptr;
		FPCGMetadataAttributeBase* LocationAttribute = nullptr;
	};
}

class FPCGFindClosestPointOnSplineElement : public TPCGTimeSlicedElementBase<PCGTimeSlice::FEmptyStruct, PCGFindClosestPointOnSplineElement::FIterationState>
{
protected:
	virtual bool PrepareDataInternal(FPCGContext* Context) const override;
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
	virtual EPCGElementExecutionLoopMode ExecutionLoopMode(const UPCGSettings* Settings) const override { return EPCGElementExecutionLoopMode::PrimaryPinAndBroadcastablePins; }
	virtual bool SupportsBasePointDataInputs(FPCGContext* InContext) const override { return true; }
};
