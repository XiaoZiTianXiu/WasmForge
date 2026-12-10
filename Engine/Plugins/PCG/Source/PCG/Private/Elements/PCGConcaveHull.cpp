// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/PCGConcaveHull.h"

#include "PCGContext.h"
#include "Data/PCGBasePointData.h"
#include "Helpers/PCGAsync.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGConcaveHull)

#define LOCTEXT_NAMESPACE "PCGConcaveHullElement"

TArray<FPCGPinProperties> UPCGConcaveHullSettings::InputPinProperties() const
{
	return Super::DefaultPointInputPinProperties();
}

TArray<FPCGPinProperties> UPCGConcaveHullSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	PinProperties.Emplace_GetRef(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Point).SetRequiredPin();
	return PinProperties;
}

FPCGElementPtr UPCGConcaveHullSettings::CreateElement() const
{
	return MakeShared<FPCGConcaveHullElement>();
}

bool FPCGConcaveHullElement::PrepareDataInternal(FPCGContext* InContext) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGConcaveHullElement::PrepareData);

	const UPCGConcaveHullSettings* Settings = InContext->GetInputSettings<UPCGConcaveHullSettings>();
	check(Settings);

	ContextType* Context = static_cast<ContextType*>(InContext);
	check(Context);

	const TArray<FPCGTaggedData> InputTaggedData = Context->InputData.GetInputsByPin(PCGPinConstants::DefaultInputLabel);

	if (InputTaggedData.IsEmpty())
	{
		return true;
	}

	Context->InitializePerExecutionState([Settings](const ContextType*, ExecStateType& OutState)
	{
		return EPCGTimeSliceInitResult::Success;
	});

	Context->InitializePerIterationStates(InputTaggedData.Num(), [&InputTaggedData, Settings, Context](IterStateType& OutState, const ExecStateType&, const uint32 IterationIndex)
	{
		const FPCGTaggedData& TaggedData = InputTaggedData[IterationIndex];
		const UPCGBasePointData* InputData = Cast<const UPCGBasePointData>(TaggedData.Data);
		if (!InputData)
		{
			PCGLog::InputOutput::LogInvalidInputDataError(Context);
			return EPCGTimeSliceInitResult::NoOperation;
		}
			
		// Store index to avoid dandling pointers related to re-allocation.
		OutState.OutputDataIndex = Context->OutputData.TaggedData.Add(TaggedData);

		// Need at least 3 points
		if (InputData->GetNumPoints() < 3)
		{
			PCGLog::LogWarningOnGraph(LOCTEXT("NotEnoughPoints", "Not enough points, skipped."));
			return EPCGTimeSliceInitResult::NoOperation;
		}

		OutState.InputData = InputData;

		// Prime Octree
		const PCGPointOctree::FPointOctree& Octree = InputData->GetPointOctree();

		return EPCGTimeSliceInitResult::Success;
	});

	return true;
}

// cf. header file for algorithm explanation
bool FPCGConcaveHullElement::ExecuteInternal(FPCGContext* InContext) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGConcaveHullElement::Execute);

	ContextType* TimeSlicedContext = static_cast<ContextType*>(InContext);
	check(TimeSlicedContext);

	if (!TimeSlicedContext->DataIsPreparedForExecution())
	{
		return true;
	}

	if (TimeSlicedContext->GetExecutionStateResult() == EPCGTimeSliceInitResult::NoOperation)
	{
		TimeSlicedContext->OutputData = TimeSlicedContext->InputData;
		return true;
	}

	const UPCGConcaveHullSettings* Settings = TimeSlicedContext->GetInputSettings<UPCGConcaveHullSettings>();
	check(Settings);

	const double Fitness = FMath::Max(Settings->Fitness, 0.0);

	return ExecuteSlice(TimeSlicedContext, [Fitness, InContext](const ContextType* Context, const ExecStateType& ExecState, IterStateType& IterState, const uint32 IterIndex)
	{
		if (Context->GetIterationStateResult(IterIndex) == EPCGTimeSliceInitResult::NoOperation)
		{
			return true;
		}
			
		if (!IterState.bPointsGathered)
		{
			// Parallel gathering of the points
			const FConstPCGPointValueRanges InRanges(IterState.InputData);
			const int32 Count = InRanges.TransformRange.Num();
						
			auto Initialize = [&IterState, Count]()
			{
				IterState.PointsPositions.SetNumUninitialized(Count);
			};
						
			auto Process = [&IterState, &InRanges](int32 StartReadIndex, int32 StartWriteIndex, int32 Count) -> int32
			{
				for (int32 i = 0; i < Count; ++i)
				{
					IterState.PointsPositions[StartWriteIndex + i] = InRanges.TransformRange[StartReadIndex + i].GetLocation();
				}
								
				return Count;
			};
			
			if (!FPCGAsync::AsyncProcessingOneToOneRangeEx(&InContext->AsyncState, Count,  Initialize, Process, /*bEnableTimeSlicing=*/true))
			{
				return false;
			}
			
			IterState.bPointsGathered = true;
			
			if (InContext->ShouldStop())
			{
				return false;
			}
		}

		if (!IterState.bConcaveHullIsInitialized)
		{
			// Start from the Convex Hull.
			ConvexHull2D::ComputeConvexHull(IterState.PointsPositions, IterState.ConcaveHullIndices);
			IterState.bConcaveHullIsInitialized = true;
			
			if (InContext->ShouldStop())
			{
				return false;
			}
		}

		const UPCGBasePointData* InputData = IterState.InputData;
		const TArray<FVector>& PointsPositions = IterState.PointsPositions;
		TArray<int32>& ConcaveHullIndices = IterState.ConcaveHullIndices;
		int32& ConcaveIndex = IterState.ConcaveIndex;

		// @todo_pcg: Avoid Copy/Insert.
		// Simplistic heuristic to reserve twice as many points.
		IterState.ConcaveHullIndices.Reserve(FMath::Min(InputData->GetNumPoints(), ConcaveHullIndices.Num() * 2));

		auto DistanceToEdge = [](const FVector& E1, const FVector& E2, const FVector& P)
		{
			FVector2D Edge = FVector2D{E2 - E1};
			const FVector2D ToPoint = FVector2D{P - E1};
			// Find the closest point that is on the edge (Dot between 0 and 1)
			const double Param = Edge.IsNearlyZero() ? 0.0 : FMath::Clamp(Edge.Dot(ToPoint) / Edge.Dot(Edge), 0.0, 1.0);
			const FVector2D ProjectedPoint = FVector2D{E1} + Param * Edge;
			return FVector2D::DistSquared(FVector2D{P}, ProjectedPoint);
		};

		const PCGPointOctree::FPointOctree& Octree = InputData->GetPointOctree();
		while (ConcaveIndex < ConcaveHullIndices.Num())
		{
			const int32 NumPointsInHull = ConcaveHullIndices.Num();

			const int32 P0Index = (ConcaveIndex - 1 + NumPointsInHull) % NumPointsInHull;
			const int32 P1Index = ConcaveIndex;
			const int32 P2Index = (ConcaveIndex + 1) % NumPointsInHull;
			const int32 P3Index = (ConcaveIndex + 2) % NumPointsInHull;

			const FVector& P0 = PointsPositions[ConcaveHullIndices[P0Index]];
			const FVector& P1 = PointsPositions[ConcaveHullIndices[P1Index]];
			const FVector& P2 = PointsPositions[ConcaveHullIndices[P2Index]];
			const FVector& P3 = PointsPositions[ConcaveHullIndices[P3Index]];

			// Find the closest inner point to P1P2, that should be closer to P1P2 than to P0-P1 and P2-P3
			// For this, iterate on all the points in the bounds, doubling the size each time
			TSet<int32> VisitedIndices;
			const FVector Middle = (P1 + P2) / 2.0;
			const double Length = FVector::Dist2D(P1, P2);

			if (FMath::IsNearlyZero(Length))
			{
				// Collocated points, ignore
				++ConcaveIndex;
				continue;
			}

			FVector Extents = FVector(Length, Length, Length);
			FBoxCenterAndExtent Bounds{Middle, Extents};

			TArray<TPair</*Index*/int32, /*Distance*/double>> Candidates;
			while (true)
			{
				auto CollectCandidate = [&VisitedIndices, &Candidates, &P0, &P1, &P2, &P3, &DistanceToEdge, &ConcaveHullIndices, &PointsPositions](const PCGPointOctree::FPointRef& InPointRef)
				{
					// Discard already seen points
					if (VisitedIndices.Contains(InPointRef.Index))
					{
						return;
					}

					VisitedIndices.Add(InPointRef.Index);

					// Discard points on the hull.
					if (ConcaveHullIndices.Contains(InPointRef.Index))
					{
						return;
					}

					const FVector& Candidate = PointsPositions[InPointRef.Index];
					const double ThisEdgeDistance = DistanceToEdge(P1, P2, Candidate);
					const double PreviousEdgeDistance = DistanceToEdge(P0, P1, Candidate);
					const double NextEdgeDistance = DistanceToEdge(P2, P3, Candidate);

					if (ThisEdgeDistance < PreviousEdgeDistance && ThisEdgeDistance < NextEdgeDistance)
					{
						Candidates.Emplace(InPointRef.Index, ThisEdgeDistance);
					}
				};

				Octree.FindElementsWithBoundsTest(Bounds, CollectCandidate);

				if (VisitedIndices.Num() == InputData->GetNumPoints() || !Candidates.IsEmpty())
				{
					break;
				}

				// Start again with bigger bounds
				Extents *= 2.0;
				Bounds = FBoxCenterAndExtent{Middle, Extents};
			}

			if (Candidates.IsEmpty())
			{
				++ConcaveIndex;
				continue;
			}

			Candidates.Sort([](const TPair<int32, double>& A, const TPair<int32, double>& B) { return A.Value < B.Value; });

			int32 ChosenPointIndex = INDEX_NONE;
			double ChosenSqDist = 0.0;
			for (const TPair<int32, double>& Candidate : Candidates)
			{
				const FVector& NewPoint = PointsPositions[Candidate.Key];

				bool bCrosses = false;
				for (int32 EdgeIdx = 0; EdgeIdx < NumPointsInHull && !bCrosses; ++EdgeIdx)
				{
					// Skip the edge being replaced and the two that share a vertex with the new edges —
					// SegmentIntersection2D's bounds are inclusive, so a shared endpoint would otherwise
					// register as a false positive crossing.
					if (EdgeIdx == P0Index || EdgeIdx == P1Index || EdgeIdx == P2Index)
					{
						continue;
					}

					const FVector& Ek1 = PointsPositions[ConcaveHullIndices[EdgeIdx]];
					const FVector& Ek2 = PointsPositions[ConcaveHullIndices[(EdgeIdx + 1) % NumPointsInHull]];

					FVector Unused;
					bCrosses = FMath::SegmentIntersection2D(P1, NewPoint, Ek1, Ek2, Unused) || 
						FMath::SegmentIntersection2D(NewPoint, P2, Ek1, Ek2, Unused);
				}

				if (!bCrosses)
				{
					ChosenPointIndex = Candidate.Key;
					ChosenSqDist = Candidate.Value;
					break;
				}
			}

			if (ChosenPointIndex == INDEX_NONE)
			{
				++ConcaveIndex;
				continue;
			}

			const double Ratio = FMath::IsNearlyZero(ChosenSqDist) ? TNumericLimits<double>::Max() : Length / FMath::Sqrt(ChosenSqDist);
			if (Ratio > Fitness)
			{
				ConcaveHullIndices.Insert(ChosenPointIndex, ConcaveIndex + 1);
			}
			else
			{
				++ConcaveIndex;
			}

			if (InContext->ShouldStop())
			{
				return false;
			}
		}

		TArray<FPCGTaggedData>& Outputs = InContext->OutputData.TaggedData;
		check(Outputs.IsValidIndex(IterState.OutputDataIndex));
		UPCGBasePointData* OutputPointData = FPCGContext::NewPointData_AnyThread(InContext);

		FPCGInitializeFromDataParams InitializeFromDataParams(InputData);
		InitializeFromDataParams.bInheritSpatialData = false;
		OutputPointData->InitializeFromDataWithParams(InitializeFromDataParams);

		OutputPointData->SetNumPoints(ConcaveHullIndices.Num());
		OutputPointData->AllocateProperties(InputData->GetAllocatedProperties());
		OutputPointData->CopyUnallocatedPropertiesFrom(InputData);

		FConstPCGPointValueRanges InRanges(InputData);
		FPCGPointValueRanges OutRanges(OutputPointData, /*bAllocate=*/false);
		int32 WriteIndex = 0;
		for (int32 Index : ConcaveHullIndices)
		{
			OutRanges.SetFromValueRanges(WriteIndex, InRanges, Index);
			++WriteIndex;
		}

		Outputs[IterState.OutputDataIndex].Data = OutputPointData;
		Outputs[IterState.OutputDataIndex].Pin = PCGPinConstants::DefaultOutputLabel;

		return true;
	});
}

#undef LOCTEXT_NAMESPACE
