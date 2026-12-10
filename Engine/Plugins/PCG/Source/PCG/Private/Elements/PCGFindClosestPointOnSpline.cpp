// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/PCGFindClosestPointOnSpline.h"

#include "PCGContext.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGSplineData.h"
#include "Elements/PCGGather.h"
#include "Helpers/PCGAsync.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttribute.h"
#include "Utils/PCGLogErrors.h"

#include "Algo/Transform.h"
#include "Components/SplineComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGFindClosestPointOnSpline)

#define LOCTEXT_NAMESPACE "PCGFindClosestPointOnSplineElement"

namespace PCGFindClosestPointOnSplineConstants
{
	const FName SplineLabel = TEXT("Spline");
}

TArray<FPCGPinProperties> UPCGFindClosestPointOnSplineSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	// The points are the primary pin (one iteration per point data), the spline is broadcastable (1:N or N:N).
	PinProperties.Emplace_GetRef(PCGPinConstants::DefaultInputLabel, EPCGDataType::Point).SetRequiredPin();
	PinProperties.Emplace_GetRef(PCGFindClosestPointOnSplineConstants::SplineLabel, EPCGDataType::Spline).SetRequiredPin();
	return PinProperties;
}

TArray<FPCGPinProperties> UPCGFindClosestPointOnSplineSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	PinProperties.Emplace(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Point);
	return PinProperties;
}

FPCGElementPtr UPCGFindClosestPointOnSplineSettings::CreateElement() const
{
	return MakeShared<FPCGFindClosestPointOnSplineElement>();
}

bool FPCGFindClosestPointOnSplineElement::PrepareDataInternal(FPCGContext* InContext) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGFindClosestPointOnSplineElement::PrepareData);

	const UPCGFindClosestPointOnSplineSettings* Settings = InContext->GetInputSettings<UPCGFindClosestPointOnSplineSettings>();
	check(Settings);

	ContextType* Context = static_cast<ContextType*>(InContext);
	check(Context);

	const TArray<FPCGTaggedData> PointInputs = Context->InputData.GetInputsByPin(PCGPinConstants::DefaultInputLabel);
	const TArray<FPCGTaggedData> SplineInputs = Context->InputData.GetInputsByPin(PCGFindClosestPointOnSplineConstants::SplineLabel);

	const int32 NumPoints = PointInputs.Num();
	const int32 NumSplines = SplineInputs.Num();

	int32 NumIterations = 0;

	const EPCGTimeSliceInitResult ExecResult = Context->InitializePerExecutionState([NumPoints, NumSplines, &NumIterations](const ContextType* Context, ExecStateType&)
	{
		if (NumPoints == 0 || NumSplines == 0)
		{
			return EPCGTimeSliceInitResult::NoOperation;
		}

		// Points are the primary pin, the spline pin must either have a single data (broadcast) or match the number of point data.
		if (NumSplines != 1 && NumSplines != NumPoints)
		{
			PCGLog::InputOutput::LogInvalidCardinalityError(PCGPinConstants::DefaultInputLabel, PCGFindClosestPointOnSplineConstants::SplineLabel, Context);
			return EPCGTimeSliceInitResult::AbortExecution;
		}

		NumIterations = NumPoints;
		return EPCGTimeSliceInitResult::Success;
	});

	if (ExecResult != EPCGTimeSliceInitResult::Success)
	{
		return true;
	}

	Context->InitializePerIterationStates(NumIterations, [&PointInputs, &SplineInputs, NumSplines, Settings, InContext](IterStateType& OutIterState, const ExecStateType&, const uint32 IterIndex)
	{
		const int32 PointIndex = static_cast<int32>(IterIndex);
		const UPCGBasePointData* InputPointData = Cast<const UPCGBasePointData>(PointInputs[PointIndex].Data);

		// Keep tags from the input even if we end up not operating on it.
		FPCGTaggedData& OutData = InContext->OutputData.TaggedData.Add_GetRef(PointInputs[PointIndex]);

		if (!InputPointData)
		{
			PCGLog::InputOutput::LogTypedDataNotFoundWarning(EPCGDataType::Point, PCGPinConstants::DefaultInputLabel, InContext);
			return EPCGTimeSliceInitResult::NoOperation;
		}

		// A single spline is broadcast to every point data, otherwise it is a 1:1 pairing.
		const int32 SplineIndex = (NumSplines == 1) ? 0 : PointIndex;
		const UPCGSplineData* SplineData = Cast<const UPCGSplineData>(SplineInputs[SplineIndex].Data);
		if (!SplineData)
		{
			PCGLog::InputOutput::LogTypedDataNotFoundWarning(EPCGDataType::Spline, PCGFindClosestPointOnSplineConstants::SplineLabel, InContext);
			return EPCGTimeSliceInitResult::NoOperation;
		}

		OutIterState.InputPointData = InputPointData;
		OutIterState.SplineData = SplineData;

		// Duplicate the input points so the output keeps all the original properties and attributes.
		OutIterState.OutputData = CastChecked<UPCGBasePointData>(InputPointData->DuplicateData(InContext));
		OutData.Data = OutIterState.OutputData;

		// Create the attributes we will fill during execution. Don't override parent so they are owned by this data.
		UPCGMetadata* OutputMetadata = OutIterState.OutputData->MutableMetadata();

		auto CreateAttribute = [OutputMetadata, InContext](FName AttributeName, const auto& DefaultValue) -> FPCGMetadataAttributeBase*
		{
			using ValueType = std::decay_t<decltype(DefaultValue)>;
			FPCGMetadataAttributeBase* Attribute = OutputMetadata->FindOrCreateAttribute<ValueType>(AttributeName, DefaultValue, /*bAllowsInterpolation=*/true, /*bOverrideParent=*/false);
			if (!Attribute)
			{
				PCGLog::Metadata::LogFailToCreateAttributeError<ValueType>(AttributeName, InContext);
			}
			return Attribute;
		};

		OutIterState.InputKeyAttribute = CreateAttribute(Settings->InputKeyAttributeName, 0.f);
		OutIterState.AlphaAttribute = CreateAttribute(Settings->AlphaAttributeName, 0.f);
		OutIterState.LocationAttribute = CreateAttribute(Settings->LocationAttributeName, FVector::ZeroVector);

		if (!OutIterState.InputKeyAttribute || !OutIterState.AlphaAttribute || !OutIterState.LocationAttribute)
		{
			return EPCGTimeSliceInitResult::NoOperation;
		}

		// Pre-allocate one metadata entry per output point (inheriting from the duplicated point's entry), so that the
		// parallel execution can write attribute values onto valid, disjoint entries without creating them concurrently.
		TArray<PCGMetadataEntryKey> SourceEntryKeys;
		SourceEntryKeys.Reserve(InputPointData->GetNumPoints());
		Algo::Transform(InputPointData->GetConstMetadataEntryValueRange(), SourceEntryKeys, [](PCGMetadataEntryKey Key) { return Key; });

		TArray<PCGMetadataEntryKey> NewEntries = OutputMetadata->AddEntries(SourceEntryKeys);
		TPCGValueRange<PCGMetadataEntryKey> OutputEntries = OutIterState.OutputData->GetMetadataEntryValueRange();
		for (int32 i = 0; i < NewEntries.Num(); ++i)
		{
			OutputEntries[i] = NewEntries[i];
		}

		// When copying the spline attributes, bring in their definitions up-front so they exist when we interpolate per point.
		if (Settings->bCopyAttributesFromSpline)
		{
			OutputMetadata->AddAttributes(SplineData->ConstMetadata());
		}

		return EPCGTimeSliceInitResult::Success;
	});

	return true;
}

bool FPCGFindClosestPointOnSplineElement::ExecuteInternal(FPCGContext* InContext) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGFindClosestPointOnSplineElement::Execute);

	ContextType* TimeSlicedContext = static_cast<ContextType*>(InContext);
	check(TimeSlicedContext);

	if (!TimeSlicedContext->DataIsPreparedForExecution())
	{
		// Nothing to do (e.g. spline pin had no data): forward the input points unchanged.
		if (TimeSlicedContext->GetExecutionStateResult() == EPCGTimeSliceInitResult::NoOperation)
		{
			TimeSlicedContext->OutputData = PCGGather::GatherDataForPin(TimeSlicedContext->InputData, PCGPinConstants::DefaultInputLabel);
		}

		return true;
	}

	const UPCGFindClosestPointOnSplineSettings* Settings = TimeSlicedContext->GetInputSettings<UPCGFindClosestPointOnSplineSettings>();
	check(Settings);

	const bool bCopyAttributes = Settings->bCopyAttributesFromSpline;

	return ExecuteSlice(TimeSlicedContext, [InContext, bCopyAttributes](const ContextType* Context, const ExecStateType&, IterStateType& IterState, const uint32 IterIndex)
	{
		if (Context->GetIterationStateResult(IterIndex) != EPCGTimeSliceInitResult::Success)
		{
			return true;
		}

		const UPCGBasePointData* InputPointData = IterState.InputPointData;
		const UPCGSplineData* SplineData = IterState.SplineData;
		const FPCGSplineStruct& SplineStruct = SplineData->SplineStruct;
		UPCGMetadata* OutputMetadata = IterState.OutputData->MutableMetadata();

		// Alpha is the progression along the spline where each segment is an equal portion, so the input key
		// (which spans one unit per segment) maps to [0, 1] by dividing by the number of segments.
		const int32 NumSegments = SplineStruct.GetNumberOfSplineSegments();
		const double InvNumSegments = NumSegments > 0 ? 1.0 / static_cast<double>(NumSegments) : 0.0;

		const TConstPCGValueRange<FTransform> PointTransforms = InputPointData->GetConstTransformValueRange();
		TPCGValueRange<PCGMetadataEntryKey> OutputEntries = IterState.OutputData->GetMetadataEntryValueRange();

		auto Initialize = []() {};

		auto ProcessRange = [&IterState, &SplineStruct, SplineData, OutputMetadata, InvNumSegments, bCopyAttributes, &PointTransforms, &OutputEntries](int32 StartReadIndex, int32 StartWriteIndex, int32 Count) -> int32
		{
			TArray<PCGMetadataEntryKey, TInlineAllocator<256>> EntriesToWrite;
			TArray<float, TInlineAllocator<256>> InputKeyValues;
			TArray<float, TInlineAllocator<256>> AlphaValues;
			TArray<FVector, TInlineAllocator<256>> LocationValues;

			EntriesToWrite.Reserve(Count);
			InputKeyValues.Reserve(Count);
			AlphaValues.Reserve(Count);
			LocationValues.Reserve(Count);

			for (int32 i = 0; i < Count; ++i)
			{
				const int32 ReadIndex = StartReadIndex + i;
				const int32 WriteIndex = StartWriteIndex + i;

				const FVector PointLocation = PointTransforms[ReadIndex].GetLocation();
				const float InputKey = SplineStruct.FindInputKeyClosestToWorldLocation(PointLocation);
				
				const FPCGSplineStruct::FSegmentInfo Info = SplineStruct.GetSegmentInfoAtInputKey(InputKey);
				
				// Verify that the segment is valid, if it is not, we discard this point
				if (Info.StartIndex == INDEX_NONE)
				{
					continue;
				}
				
				const double Alpha = FMath::Clamp((Info.StartIndex + static_cast<double>(Info.Ratio)) * InvNumSegments, 0.0, 1.0);
				EntriesToWrite.Add(OutputEntries[WriteIndex]);
				InputKeyValues.Add(InputKey);
				AlphaValues.Add(static_cast<float>(Alpha));
				LocationValues.Add(SplineStruct.GetLocationAtSplineInputKey(InputKey, ESplineCoordinateSpace::World));

				// Copy the spline's attributes, interpolated at this input key, onto the point's (pre-allocated) entry.
				if (bCopyAttributes)
				{
					SplineData->WriteMetadataToEntry(InputKey, OutputEntries[WriteIndex], OutputMetadata);
				}
			}

			// Write each attribute in a single bulk set per chunk (mirrors PCGFindClosestPoint).
			IterState.InputKeyAttribute->SetValues<float>(EntriesToWrite, InputKeyValues);
			IterState.AlphaAttribute->SetValues<float>(EntriesToWrite, AlphaValues);
			IterState.LocationAttribute->SetValues<FVector>(EntriesToWrite, LocationValues);

			return Count;
		};

		return FPCGAsync::AsyncProcessingOneToOneRangeEx(&InContext->AsyncState, InputPointData->GetNumPoints(), Initialize, ProcessRange, /*bEnableTimeSlicing=*/true);
	});
}

#undef LOCTEXT_NAMESPACE
