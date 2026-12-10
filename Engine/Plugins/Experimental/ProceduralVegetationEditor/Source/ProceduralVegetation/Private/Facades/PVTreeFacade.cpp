// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Facades/PVTreeFacade.h"

#include "Facades/PVBranchFacade.h"
#include "Facades/PVFoliageFacade.h"
#include "Facades/PVMetaInfoFacade.h"
#include "Facades/PVPointFacade.h"
#include "Helpers/PVAttributesHelper.h"
#include "Helpers/PVPlantTraversalHelper.h"

#include "GeometryCollection/ManagedArrayAccessor.h"

namespace PV::Facades::Private
{
	/** Finds a branch index from its branch number. Uses an array for dense branch numbers and a map for sparse ones. */
	class FBranchIndexLookup
	{
	public:
		explicit FBranchIndexLookup(const FBranchFacade& BranchFacade)
		{
			constexpr int64 MaxArrayEntriesPerBranch = 8;

			const int32 NumBranches = BranchFacade.GetElementCount();

			int32 MaxBranchNumber = 0;
			for (int32 BranchIndex = 0; BranchIndex < NumBranches; ++BranchIndex)
			{
				MaxBranchNumber = FMath::Max(MaxBranchNumber, BranchFacade.GetBranchNumber(BranchIndex));
			}

			bUseArray = MaxBranchNumber < FMath::Max<int64>(NumBranches, 1) * MaxArrayEntriesPerBranch;
			if (bUseArray)
			{
				IndexByNumber.Init(INDEX_NONE, MaxBranchNumber + 1);
			}
			else
			{
				IndexByNumberMap.Reserve(NumBranches);
			}

			for (int32 BranchIndex = 0; BranchIndex < NumBranches; ++BranchIndex)
			{
				const int32 BranchNumber = BranchFacade.GetBranchNumber(BranchIndex);
				if (BranchNumber <= 0)
				{
					continue;
				}

				if (bUseArray)
				{
					if (IndexByNumber[BranchNumber] == INDEX_NONE)
					{
						IndexByNumber[BranchNumber] = BranchIndex;
					}
				}
				else if (!IndexByNumberMap.Contains(BranchNumber))
				{
					IndexByNumberMap.Add(BranchNumber, BranchIndex);
				}
			}
		}

		int32 Find(const int32 BranchNumber) const
		{
			if (BranchNumber <= 0)
			{
				return INDEX_NONE;
			}

			if (bUseArray)
			{
				return IndexByNumber.IsValidIndex(BranchNumber) ? IndexByNumber[BranchNumber] : INDEX_NONE;
			}

			const int32* BranchIndex = IndexByNumberMap.Find(BranchNumber);
			return BranchIndex ? *BranchIndex : INDEX_NONE;
		}

	private:
		TArray<int32> IndexByNumber;
		TMap<int32, int32> IndexByNumberMap;
		bool bUseArray = true;
	};

	static TArray<int32> BuildParentIndices(const FBranchFacade& BranchFacade, const FBranchIndexLookup& BranchIndexLookup)
	{
		const int32 NumBranches = BranchFacade.GetElementCount();

		TArray<int32> ParentIndices;
		ParentIndices.SetNumUninitialized(NumBranches);
		for (int32 BranchIndex = 0; BranchIndex < NumBranches; ++BranchIndex)
		{
			ParentIndices[BranchIndex] = BranchFacade.IsTrunk(BranchIndex)
				? INDEX_NONE
				: BranchIndexLookup.Find(BranchFacade.GetParentBranchNumber(BranchIndex));
		}
		return ParentIndices;
	}

	static TArray<bool> BuildBranchesWithChildren(const TArray<int32>& ParentIndices, const TArray<bool>& BranchesToRemove)
	{
		TArray<bool> BranchesWithChildren;
		BranchesWithChildren.Init(false, ParentIndices.Num());
		for (int32 BranchIndex = 0; BranchIndex < ParentIndices.Num(); ++BranchIndex)
		{
			const int32 ParentIndex = ParentIndices[BranchIndex];
			if (ParentIndex != INDEX_NONE && !BranchesToRemove[BranchIndex])
			{
				BranchesWithChildren[ParentIndex] = true;
			}
		}
		return BranchesWithChildren;
	}

	/** True when the branch cannot be grown or meshed once PointsToRemove are gone. BranchesWithChildren is only read when bKeepSeeds is set. */
	static bool IsDegenerateBranch(const FBranchFacade& BranchFacade, const TArray<int32>& ParentIndices, const TArray<bool>& PointsToRemove,
		const TArray<bool>& BranchesWithChildren, const bool bKeepSeeds, const int32 BranchIndex)
	{
		const TArray<int32>& BranchPoints = BranchFacade.GetPoints(BranchIndex);

		int32 NumKeptPoints = 0;
		for (const int32 PointIndex : BranchPoints)
		{
			if (PointsToRemove.IsValidIndex(PointIndex) && !PointsToRemove[PointIndex])
			{
				++NumKeptPoints;
			}
		}

		const int32 ParentIndex = ParentIndices[BranchIndex];
		if (BranchFacade.IsTrunk(BranchIndex))
		{
			const bool bIsSeed = bKeepSeeds && BranchPoints.Num() == 1 && NumKeptPoints == 1 && !BranchesWithChildren[BranchIndex];
			return NumKeptPoints < 2 && !bIsSeed;
		}

		if (NumKeptPoints < 2 || ParentIndex == INDEX_NONE)
		{
			return true;
		}

		const int32 RootPoint = BranchPoints[0];
		return !PointsToRemove.IsValidIndex(RootPoint) || PointsToRemove[RootPoint] || !BranchFacade.GetPoints(ParentIndex).Contains(RootPoint);
	}

	/** Marks the degenerate branches and their subtrees, and adds the newly marked branches to OutMarkedBranches. */
	static void MarkDegenerateSubtrees(const FBranchFacade& BranchFacade, const TArray<int32>& ParentIndices, const TArray<bool>& PointsToRemove,
		const bool bKeepSeeds, TArray<bool>& InOutBranchesToRemove, TArray<int32>& OutMarkedBranches)
	{
		const int32 NumBranches = ParentIndices.Num();
		const TArray<bool> BranchesWithChildren = bKeepSeeds ? BuildBranchesWithChildren(ParentIndices, InOutBranchesToRemove) : TArray<bool>();

		for (int32 BranchIndex = 0; BranchIndex < NumBranches; ++BranchIndex)
		{
			if (!InOutBranchesToRemove[BranchIndex]
				&& IsDegenerateBranch(BranchFacade, ParentIndices, PointsToRemove, BranchesWithChildren, bKeepSeeds, BranchIndex))
			{
				InOutBranchesToRemove[BranchIndex] = true;
				OutMarkedBranches.Add(BranchIndex);
			}
		}

		if (OutMarkedBranches.IsEmpty())
		{
			return;
		}

		bool bMarkedChild = true;
		while (bMarkedChild)
		{
			bMarkedChild = false;
			for (int32 BranchIndex = 0; BranchIndex < NumBranches; ++BranchIndex)
			{
				const int32 ParentIndex = ParentIndices[BranchIndex];
				if (!InOutBranchesToRemove[BranchIndex] && ParentIndex != INDEX_NONE && InOutBranchesToRemove[ParentIndex])
				{
					InOutBranchesToRemove[BranchIndex] = true;
					OutMarkedBranches.Add(BranchIndex);
					bMarkedChild = true;
				}
			}
		}
	}

	static void MarkPointsAndFoliageOfBranches(const FManagedArrayCollection& Collection, const FBranchFacade& BranchFacade,
		const TArray<bool>& BranchesToRemove, const TArray<int32>& MarkedBranches, TArray<bool>& InOutPointsToRemove,
		TArray<bool>& InOutFoliageInstancesToRemove)
	{
		TArray<bool> KeptPoints;
		KeptPoints.Init(false, InOutPointsToRemove.Num());
		for (int32 BranchIndex = 0; BranchIndex < BranchesToRemove.Num(); ++BranchIndex)
		{
			if (!BranchesToRemove[BranchIndex])
			{
				for (const int32 PointIndex : BranchFacade.GetPoints(BranchIndex))
				{
					if (KeptPoints.IsValidIndex(PointIndex))
					{
						KeptPoints[PointIndex] = true;
					}
				}
			}
		}

		const FFoliageFacade FoliageFacade(Collection);
		const int32 NumFoliageInstances = FoliageFacade.GetElementCount();
		if (NumFoliageInstances > 0 && InOutFoliageInstancesToRemove.Num() != NumFoliageInstances)
		{
			InOutFoliageInstancesToRemove.SetNumZeroed(NumFoliageInstances);
		}

		for (const int32 BranchIndex : MarkedBranches)
		{
			for (const int32 PointIndex : BranchFacade.GetPoints(BranchIndex))
			{
				if (KeptPoints.IsValidIndex(PointIndex) && !KeptPoints[PointIndex])
				{
					InOutPointsToRemove[PointIndex] = true;
				}
			}

			for (const int32 FoliageInstanceIndex : FoliageFacade.GetFoliageEntryIdsForBranch(BranchIndex))
			{
				if (InOutFoliageInstancesToRemove.IsValidIndex(FoliageInstanceIndex))
				{
					InOutFoliageInstancesToRemove[FoliageInstanceIndex] = true;
				}
			}
		}
	}

	/** Marks the degenerate branches of Collection and their subtrees, with the points and foliage only they use. Returns how many branches it marked. */
	static int32 MarkDegenerateBranches(const FManagedArrayCollection& Collection, const bool bKeepSeeds, TArray<bool>& InOutPointsToRemove,
		TArray<bool>& InOutBranchesToRemove, TArray<bool>& InOutFoliageInstancesToRemove)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(PV::Facades::Private::MarkDegenerateBranches);

		const FBranchFacade BranchFacade(Collection);
		const int32 NumBranches = BranchFacade.GetElementCount();
		if (NumBranches == 0 || InOutBranchesToRemove.Num() != NumBranches)
		{
			return 0;
		}

		const TArray<int32> ParentIndices = BuildParentIndices(BranchFacade, FBranchIndexLookup(BranchFacade));

		TArray<int32> MarkedBranches;
		MarkDegenerateSubtrees(BranchFacade, ParentIndices, InOutPointsToRemove, bKeepSeeds, InOutBranchesToRemove, MarkedBranches);
		if (!MarkedBranches.IsEmpty())
		{
			MarkPointsAndFoliageOfBranches(Collection, BranchFacade, InOutBranchesToRemove, MarkedBranches, InOutPointsToRemove,
				InOutFoliageInstancesToRemove);
		}
		return MarkedBranches.Num();
	}

	static bool HasDanglingBranchNumbers(const FBranchFacade& BranchFacade, const FBranchIndexLookup& BranchIndexLookup)
	{
		const int32 NumBranches = BranchFacade.GetElementCount();
		for (int32 BranchIndex = 0; BranchIndex < NumBranches; ++BranchIndex)
		{
			for (const int32 ChildNumber : BranchFacade.GetChildren(BranchIndex))
			{
				if (BranchIndexLookup.Find(ChildNumber) == INDEX_NONE)
				{
					return true;
				}
			}

			for (const int32 ParentNumber : BranchFacade.GetParents(BranchIndex))
			{
				if (ParentNumber != 0 && BranchIndexLookup.Find(ParentNumber) == INDEX_NONE)
				{
					return true;
				}
			}
		}
		return false;
	}
}

namespace PV::Facades
{
	FRemoveEntriesResult FTreeFacade::RemoveEntriesAndReIndexAttributes(FManagedArrayCollection& OutCollection, TArray<bool>& PointsToRemove,
		TArray<bool>& BranchesToRemove, TArray<bool>& FoliageInstancesToRemove)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(PV::Facades::FTreeFacade::RemoveEntriesAndReIndexAttributes);

		Private::MarkDegenerateBranches(OutCollection, /*bKeepSeeds=*/true, PointsToRemove, BranchesToRemove, FoliageInstancesToRemove);

		FBranchFacade BranchFacadeOut(OutCollection);
		FPointFacade PointFacadeOut(OutCollection);
		FFoliageFacade FoliageFacadeOut(OutCollection);

		TMap<int32, int32> PointsOldIDsToNewIDs = IShrinkable::RemoveEntries(PointFacadeOut, PointsToRemove);
		TMap<int32, int32> BranchesOldIDsToNewIDs = IShrinkable::RemoveEntries(BranchFacadeOut, BranchesToRemove);
		TMap<int32, int32> FoliageInstancesOldIDsToNewIDs = IShrinkable::RemoveEntries(FoliageFacadeOut, FoliageInstancesToRemove);

		const int32 NumOfBranches = BranchFacadeOut.GetElementCount();
		TSet<int32> CurrentBranchNumbers;
		CurrentBranchNumbers.Reserve(NumOfBranches);
		for (int32 BranchIndex = 0; BranchIndex < NumOfBranches; ++BranchIndex)
		{
			CurrentBranchNumbers.Add(BranchFacadeOut.GetBranchNumber(BranchIndex));
		}

		for (int32 BranchIndex = 0; BranchIndex < NumOfBranches; ++BranchIndex)
		{
			TArray<int32> UpdatedPoints;
			const TArray<int32>& BranchPoints = BranchFacadeOut.GetPoints(BranchIndex);
			for (const int32& PointIndex : BranchPoints)
			{
				if (PointsOldIDsToNewIDs.Contains(PointIndex))
				{
					UpdatedPoints.Add(PointsOldIDsToNewIDs[PointIndex]);
				}
				else if (!PointsToRemove[PointIndex])
				{
					UpdatedPoints.Add(PointIndex);
				}
			}
			BranchFacadeOut.SetPoints(BranchIndex, UpdatedPoints);

			TArray<int32> UpdatedParents;
			const TArray<int32>& BranchParents = BranchFacadeOut.GetParents(BranchIndex);
			for (const int32& BranchNumber : BranchParents)
			{
				if (BranchNumber == 0 || CurrentBranchNumbers.Contains(BranchNumber))
				{
					UpdatedParents.Add(BranchNumber);
				}
			}
			BranchFacadeOut.SetParents(BranchIndex, UpdatedParents);

			TArray<int32> UpdatedChildren;
			const TArray<int32>& BranchChildren = BranchFacadeOut.GetChildren(BranchIndex);
			for (const int32& BranchNumber : BranchChildren)
			{
				if (CurrentBranchNumbers.Contains(BranchNumber))
				{
					UpdatedChildren.Add(BranchNumber);
				}
			}
			BranchFacadeOut.SetChildren(BranchIndex, UpdatedChildren);

			TArray<int32> UpdatedFoliageInstances;
			const TArray<int32>& FoliageInstances = FoliageFacadeOut.GetFoliageEntryIdsForBranch(BranchIndex);
			for (const int32& FoliageInstanceIndex : FoliageInstances)
			{
				if (FoliageInstancesOldIDsToNewIDs.Contains(FoliageInstanceIndex))
				{
					const int32 NewFoliageInstanceID = FoliageInstancesOldIDsToNewIDs[FoliageInstanceIndex];
					UpdatedFoliageInstances.Add(NewFoliageInstanceID);
					FoliageFacadeOut.SetFoliageBranchId(NewFoliageInstanceID, BranchIndex);
				}
				else if (!FoliageInstancesToRemove[FoliageInstanceIndex])
				{
					UpdatedFoliageInstances.Add(FoliageInstanceIndex);
				}
			}
			FoliageFacadeOut.SetFoliageIdsArray(BranchIndex, UpdatedFoliageInstances);
		}

		FRemoveEntriesResult Result = {
			.PointsOldIDsToNewIDs = MoveTemp(PointsOldIDsToNewIDs),
			.BranchesOldIDsToNewIDs = MoveTemp(BranchesOldIDsToNewIDs),
			.FoliageInstancesOldIDsToNewIDs = MoveTemp(FoliageInstancesOldIDsToNewIDs)
		};

		return Result;
	}

	int32 FTreeFacade::RemoveDegenerateBranches(FManagedArrayCollection& InOutCollection, const bool bKeepSeeds)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(PV::Facades::FTreeFacade::RemoveDegenerateBranches);

		const FManagedArrayCollection& Collection = InOutCollection;
		const FBranchFacade BranchFacade(Collection);
		const FPointFacade PointFacade(Collection);
		if (!BranchFacade.IsValid() || !PointFacade.IsValid())
		{
			return 0;
		}

		TArray<bool> PointsToRemove;
		PointsToRemove.Init(false, PointFacade.GetElementCount());
		TArray<bool> BranchesToRemove;
		BranchesToRemove.Init(false, BranchFacade.GetElementCount());
		TArray<bool> FoliageInstancesToRemove;
		FoliageInstancesToRemove.Init(false, FFoliageFacade(Collection).GetElementCount());

		const int32 NumRemovedBranches = Private::MarkDegenerateBranches(Collection, bKeepSeeds, PointsToRemove, BranchesToRemove,
			FoliageInstancesToRemove);
		if (NumRemovedBranches == 0 && !Private::HasDanglingBranchNumbers(BranchFacade, Private::FBranchIndexLookup(BranchFacade)))
		{
			return 0;
		}

		RemoveEntriesAndReIndexAttributes(InOutCollection, PointsToRemove, BranchesToRemove, FoliageInstancesToRemove);
		return NumRemovedBranches;
	}

	bool FTreeFacade::HasDegenerateBranches(const FManagedArrayCollection& Collection, const bool bKeepSeeds)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(PV::Facades::FTreeFacade::HasDegenerateBranches);

		const FBranchFacade BranchFacade(Collection);
		const FPointFacade PointFacade(Collection);
		if (!BranchFacade.IsValid() || !PointFacade.IsValid())
		{
			return false;
		}

		const int32 NumBranches = BranchFacade.GetElementCount();
		const Private::FBranchIndexLookup BranchIndexLookup(BranchFacade);
		const TArray<int32> ParentIndices = Private::BuildParentIndices(BranchFacade, BranchIndexLookup);

		TArray<bool> PointsToRemove;
		PointsToRemove.Init(false, PointFacade.GetElementCount());
		TArray<bool> BranchesToRemove;
		BranchesToRemove.Init(false, NumBranches);
		const TArray<bool> BranchesWithChildren = bKeepSeeds ? Private::BuildBranchesWithChildren(ParentIndices, BranchesToRemove) : TArray<bool>();

		for (int32 BranchIndex = 0; BranchIndex < NumBranches; ++BranchIndex)
		{
			if (Private::IsDegenerateBranch(BranchFacade, ParentIndices, PointsToRemove, BranchesWithChildren, bKeepSeeds, BranchIndex))
			{
				return true;
			}
		}
		return Private::HasDanglingBranchNumbers(BranchFacade, BranchIndexLookup);
	}

	void FTreeFacade::RemoveBranches(const FBranchFacade& InBranchFacade, TArray<int>& InBranchesToRemove, FManagedArrayCollection& OutCollection)
	{
		FBranchFacade BranchFacadeOut(OutCollection);
		FPointFacade PointFacadeOut(OutCollection);
		FFoliageFacade FoliageFacadeOut(OutCollection);

		for (int32 i = InBranchesToRemove.Num() - 1; i >= 0 ; i--)
		{
			GatherChildBranches(InBranchFacade, InBranchesToRemove[i], InBranchesToRemove);
		}
			
		TArray<bool> BranchesToRemove;
		BranchesToRemove.Init(false, BranchFacadeOut.GetElementCount());

		TArray<bool> PointsToRemove;
		PointsToRemove.Init(false, PointFacadeOut.GetElementCount());
	
		TArray<bool> FoliageInstancesToRemove;
		FoliageInstancesToRemove.Init(false, FoliageFacadeOut.GetElementCount());
	
		for (int32 i = 0; i < InBranchesToRemove.Num(); i++)
		{
			const int BranchIndex = InBranchesToRemove[i];
			
			BranchesToRemove[InBranchesToRemove[i]] = true;

			const int Generation = BranchFacadeOut.GetHierarchyGenerationNumber(BranchIndex);
			const int SourceBudNumber = BranchFacadeOut.GetBranchSourceBudNumber(BranchIndex);
			
			for (const int32& P : BranchFacadeOut.GetPoints(InBranchesToRemove[i]))
			{
				if (!PointFacadeOut.IsFusedPoint(Generation, SourceBudNumber, P))
				{
					PointsToRemove[P] = true;
				}
			}
			for (const int32& FId : FoliageFacadeOut.GetFoliageEntryIdsForBranch(InBranchesToRemove[i]))
			{
				FoliageInstancesToRemove[FId] = true;
			}	
		}

		FRemoveEntriesResult RemoveEntriesResult = RemoveEntriesAndReIndexAttributes(
			OutCollection, PointsToRemove, BranchesToRemove, FoliageInstancesToRemove);
	}

	int32 FTreeFacade::GetBranchGenerationNumber(const FManagedArrayCollection& Collection, int32 BranchIndex)
	{
		const auto BudDevelopmentAttribute = PV::FBudDevelopmentAttribute::GetAttribute(Collection);
		const auto BranchPointsAttribute = PV::FBranchPointsAttribute::GetAttribute(Collection);
		const auto BranchParentNumberAttribute = PV::FBranchParentNumberAttribute::GetAttribute(Collection);
		return PV::AttributesHelper::GetBranchGeneration(
			BudDevelopmentAttribute,
			BranchPointsAttribute,
			BranchParentNumberAttribute,
			BranchIndex
		);
	}

	TArray<float> FTreeFacade::GetVisualizationValues(const FManagedArrayCollection& Collection, ESkeletonVisualizationModes VisualizationMode)
	{
		TArray<float> VisualizationValues;

		switch (VisualizationMode)
		{
		case ESkeletonVisualizationModes::None:
			{
				break;
			}
		case ESkeletonVisualizationModes::GravitationalStress:
			{
				const PV::FBranchPointsAttributeConstView               BranchPointsAttribute         = PV::FBranchPointsAttribute::FindAttribute(Collection);
				const PV::FBudDirectionAttributeConstView               BudDirectionAttribute         = PV::FBudDirectionAttribute::FindAttribute(Collection);
				const PV::FBudLateralMeristemAttributeConstView         BudLateralMeristemAttribute   = PV::FBudLateralMeristemAttribute::FindAttribute(Collection);
				const PV::FDetailAbscissionSenescenseAttributeConstView AbscissionSenescenseAttribute = PV::FDetailAbscissionSenescenseAttribute::FindAttribute(Collection);
				const PV::FBranchParentNumberAttributeConstView         BranchParentNumberAttribute   = PV::FBranchParentNumberAttribute::FindAttribute(Collection);
				const PV::FBranchNumberAttributeConstView               BranchNumberAttribute         = PV::FBranchNumberAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BranchPointsAttribute, BudDirectionAttribute, BudLateralMeristemAttribute, AbscissionSenescenseAttribute, BranchParentNumberAttribute, BranchNumberAttribute))
				{
					VisualizationValues.SetNum(BudDirectionAttribute.Num());
					const float WeightAbscissionThreshold = 1 - AbscissionSenescenseAttribute[0].GravitationalAbscissionFactor;

					for (int32 BranchIndex = 0; BranchIndex < BranchPointsAttribute.Num(); ++BranchIndex)
					{
						const TArray<int32>& BranchPoints  = BranchPointsAttribute[BranchIndex];
						if (BranchPoints.Num() < 2)
						{
							continue;
						}
						
						const FVector3f FirstBudDirection  = BudDirectionAttribute[BranchPoints[0]].Apical;
						const FVector3f SecondBudDirection = BudDirectionAttribute[BranchPoints[1]].Apical;
						const float BirthParentChildDot    = BudLateralMeristemAttribute[BranchPoints[1]].ParentDot;

						const float GravityParentChildDot = FVector3f::DotProduct(SecondBudDirection, FirstBudDirection);
						const float GravitationalPressure = FMath::GetMappedRangeValueUnclamped(
							FVector2f{0.0f, WeightAbscissionThreshold},
							FVector2f{0.0f, 1.0f},
							BirthParentChildDot - GravityParentChildDot
						);
						const bool bIsTrunk = PV::PlantTraversalHelper::IsTrunk(BranchParentNumberAttribute, BranchIndex);
						const int32 StartIndex = bIsTrunk ? 0 : 1;
						for (int32 BranchPointIndex = StartIndex; BranchPointIndex < BranchPoints.Num(); ++BranchPointIndex)
						{
							VisualizationValues[BranchPoints[BranchPointIndex]] = GravitationalPressure;
						}
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::CellDensity:
			{
				const PV::FBranchPointsAttributeConstView            BranchPointsAttribute       = PV::FBranchPointsAttribute::FindAttribute(Collection);
				const PV::FBudLateralMeristemAttributeConstView      BudLateralMeristemAttribute = PV::FBudLateralMeristemAttribute::FindAttribute(Collection);
				const PV::FDetailLateralElongationAttributeConstView LateralElongationAttribute  = PV::FDetailLateralElongationAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BranchPointsAttribute, BudLateralMeristemAttribute, LateralElongationAttribute))
				{
					VisualizationValues.SetNum(BudLateralMeristemAttribute.Num());
					const float CellDensityMax = LateralElongationAttribute[0].Elongation * 100.0f;

					for (int32 BranchIndex = 0; BranchIndex < BranchPointsAttribute.Num(); ++BranchIndex)
					{
						const TArray<int32>& BranchPoints = BranchPointsAttribute[BranchIndex];
						for (const int32 BranchPointIndex : BranchPoints)
						{
							const float CurrentLateralMeristem = BudLateralMeristemAttribute[BranchPointIndex].LateralMeristem;
							VisualizationValues[BranchPointIndex] = FMath::GetMappedRangeValueClamped(
								FVector2f{0.0f, CellDensityMax},
								FVector2f{0.0f, 1.0f},
								CurrentLateralMeristem
							);
						}
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::CellWeight:
			{
				const PV::FBranchPointsAttributeConstView            BranchPointsAttribute       = PV::FBranchPointsAttribute::FindAttribute(Collection);
				const PV::FBudLateralMeristemAttributeConstView      BudLateralMeristemAttribute = PV::FBudLateralMeristemAttribute::FindAttribute(Collection);
				const PV::FDetailLateralElongationAttributeConstView LateralElongationAttribute  = PV::FDetailLateralElongationAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BranchPointsAttribute, BudLateralMeristemAttribute, LateralElongationAttribute))
				{
					VisualizationValues.SetNum(BudLateralMeristemAttribute.Num());
					const float CellWeight = LateralElongationAttribute[0].WhorledImpact;

					for (int32 BranchIndex = 0; BranchIndex < BranchPointsAttribute.Num(); ++BranchIndex)
					{
						const TArray<int32>& BranchPoints = BranchPointsAttribute[BranchIndex];
						for (const int32 BranchPointIndex : BranchPoints)
						{
							const float CurrentLateralWeight = BudLateralMeristemAttribute[BranchPointIndex].Davinci * CellWeight;
							VisualizationValues[BranchPointIndex] = FMath::Clamp(CurrentLateralWeight, 0.0f, 1.0f);
						}
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::LightSenescence:
			{
				const PV::FBranchPointsAttributeConstView               BranchPointsAttribute         = PV::FBranchPointsAttribute::FindAttribute(Collection);
				const PV::FBranchNumberAttributeConstView               BranchNumberAttribute         = PV::FBranchNumberAttribute::FindAttribute(Collection);
				const PV::FBudDevelopmentAttributeConstView             BudDevelopmentAttribute       = PV::FBudDevelopmentAttribute::FindAttribute(Collection);
				const PV::FDetailAbscissionSenescenseAttributeConstView AbscissionSenescenseAttribute = PV::FDetailAbscissionSenescenseAttribute::FindAttribute(Collection);
				const PV::FBranchParentNumberAttributeConstView         BranchParentNumberAttribute   = PV::FBranchParentNumberAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BranchPointsAttribute, BranchNumberAttribute, BudDevelopmentAttribute, AbscissionSenescenseAttribute, BranchParentNumberAttribute))
				{
					VisualizationValues.SetNum(BudDevelopmentAttribute.Num());
					const float LightAbscissionMin = AbscissionSenescenseAttribute[0].LightAbscissionMin;
					const float LightAbscissionMax = AbscissionSenescenseAttribute[0].LightAbscissionMax;

					for (int32 BranchIndex = 0; BranchIndex < BranchPointsAttribute.Num(); ++BranchIndex)
					{
						const TArray<int32>& BranchPoints = BranchPointsAttribute[BranchIndex];
						if (BranchPoints.Num() < 2)
						{
							continue;
						}

						const int32 BranchNumber = BranchNumberAttribute[BranchIndex];
						FRandomStream RandomStream(BranchNumber);

						const int32 LightSenescence = BudDevelopmentAttribute[BranchPoints[1]].LightSenescense;
						const float LightAbscissionThreshold = FMath::RoundToInt32(RandomStream.FRandRange(LightAbscissionMin, LightAbscissionMax));
						const float LightSenescenceValue = FMath::GetMappedRangeValueUnclamped(
							FVector2f{0.0f, LightAbscissionThreshold},
							FVector2f{0.0f, 1.0f},
							LightSenescence
						);
						const bool bIsTrunk = PV::PlantTraversalHelper::IsTrunk(BranchParentNumberAttribute, BranchIndex);
						const int32 StartIndex = bIsTrunk ? 0 : 1;
						for (int32 BranchPointIndex = StartIndex; BranchPointIndex < BranchPoints.Num(); ++BranchPointIndex)
						{
							VisualizationValues[BranchPoints[BranchPointIndex]] = LightSenescenceValue;
						}
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::BranchLight:
			{
				const PV::FBranchPointsAttributeConstView       BranchPointsAttribute       = PV::FBranchPointsAttribute::FindAttribute(Collection);
				const PV::FBudLightDetectedAttributeConstView   BudLightDetectedAttribute   = PV::FBudLightDetectedAttribute::FindAttribute(Collection);
				const PV::FBranchParentNumberAttributeConstView BranchParentNumberAttribute = PV::FBranchParentNumberAttribute::FindAttribute(Collection);
				const PV::FBranchNumberAttributeConstView       BranchNumberAttribute       = PV::FBranchNumberAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BranchPointsAttribute, BudLightDetectedAttribute, BranchParentNumberAttribute, BranchNumberAttribute))
				{
					VisualizationValues.SetNum(BudLightDetectedAttribute.Num());
					for (int32 BranchIndex = 0; BranchIndex < BranchPointsAttribute.Num(); ++BranchIndex)
					{
						const TArray<int32>& BranchPoints = BranchPointsAttribute[BranchIndex];
						if (BranchPoints.Num() < 2)
						{
							continue;
						}

						const float LightDetected = BudLightDetectedAttribute[BranchPoints[1]].Branch;
						const bool bIsTrunk = PV::PlantTraversalHelper::IsTrunk(BranchParentNumberAttribute, BranchIndex);
						const int32 StartIndex = bIsTrunk ? 0 : 1;
						for (int32 BranchPointIndex = StartIndex; BranchPointIndex < BranchPoints.Num(); ++BranchPointIndex)
						{
							VisualizationValues[BranchPoints[BranchPointIndex]] = LightDetected;
						}
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::LightAbscissionRetention:
			{
				const PV::FBranchPointsAttributeConstView               BranchPointsAttribute         = PV::FBranchPointsAttribute::FindAttribute(Collection);
				const PV::FBudLateralMeristemAttributeConstView         BudLateralMeristemAttribute   = PV::FBudLateralMeristemAttribute::FindAttribute(Collection);
				const PV::FDetailAbscissionSenescenseAttributeConstView AbscissionSenescenseAttribute = PV::FDetailAbscissionSenescenseAttribute::FindAttribute(Collection);
				const PV::FDetailLateralElongationAttributeConstView    LateralElongationAttribute    = PV::FDetailLateralElongationAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BranchPointsAttribute, BudLateralMeristemAttribute, AbscissionSenescenseAttribute, LateralElongationAttribute))
				{
					VisualizationValues.SetNum(BudLateralMeristemAttribute.Num());
					const float LightRetention    = AbscissionSenescenseAttribute[0].LightScaleRetention;
					const float LateralElongation = LateralElongationAttribute[0].Elongation;

					for (int32 BranchIndex = 0; BranchIndex < BranchPointsAttribute.Num(); ++BranchIndex)
					{
						const TArray<int32>& BranchPoints = BranchPointsAttribute[BranchIndex];
						for (const int32 BranchPointIndex : BranchPoints)
						{
							const float LateralMeristem = BudLateralMeristemAttribute[BranchPointIndex].LateralMeristem;
							const float LightRetentionThreshold = (LateralElongation * 100.0f) * (1 - LightRetention);
							const float LightRetentionValue = FMath::GetMappedRangeValueUnclamped(
								FVector2f{0.0f, LightRetentionThreshold},
								FVector2f{0.0f, 1.0f},
								LateralMeristem
							);
							VisualizationValues[BranchPointIndex] = LightRetentionValue;
						}
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::AgeSenescence:
			{
				const PV::FBranchPointsAttributeConstView               BranchPointsAttribute         = PV::FBranchPointsAttribute::FindAttribute(Collection);
				const PV::FBranchNumberAttributeConstView               BranchNumberAttribute         = PV::FBranchNumberAttribute::FindAttribute(Collection);
				const PV::FBudDevelopmentAttributeConstView             BudDevelopmentAttribute       = PV::FBudDevelopmentAttribute::FindAttribute(Collection);
				const PV::FDetailAbscissionSenescenseAttributeConstView AbscissionSenescenseAttribute = PV::FDetailAbscissionSenescenseAttribute::FindAttribute(Collection);
				const PV::FBranchParentNumberAttributeConstView         BranchParentNumberAttribute   = PV::FBranchParentNumberAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BranchPointsAttribute, BranchNumberAttribute, BudDevelopmentAttribute, AbscissionSenescenseAttribute, BranchParentNumberAttribute))
				{
					VisualizationValues.SetNum(BudDevelopmentAttribute.Num());
					const float AgeAbscissionMin = AbscissionSenescenseAttribute[0].AgeAbscissionMin;
					const float AgeAbscissionMax = AbscissionSenescenseAttribute[0].AgeAbscissionMax;

					for (int32 BranchIndex = 0; BranchIndex < BranchPointsAttribute.Num(); ++BranchIndex)
					{
						const TArray<int32>& BranchPoints = BranchPointsAttribute[BranchIndex];
						if (BranchPoints.Num() < 2)
						{
							continue;
						}

						const int32 BranchNumber = BranchNumberAttribute[BranchIndex];
						FRandomStream RandomStream(BranchNumber);

						const int32 AgeSenescence = BudDevelopmentAttribute[BranchPoints[1]].AgeSenescense;
						const float AgeAbscissionThreshold = FMath::RoundToInt32(RandomStream.FRandRange(AgeAbscissionMin, AgeAbscissionMax));
						const float AgeSenescenceValue = FMath::GetMappedRangeValueUnclamped(
							FVector2f{0.0f, AgeAbscissionThreshold},
							FVector2f{0.0f, 1.0f},
							AgeSenescence
						);
						const bool bIsTrunk = PV::PlantTraversalHelper::IsTrunk(BranchParentNumberAttribute, BranchIndex);
						const int32 StartIndex = bIsTrunk ? 0 : 1;
						for (int32 BranchPointIndex = StartIndex; BranchPointIndex < BranchPoints.Num(); ++BranchPointIndex)
						{
							VisualizationValues[BranchPoints[BranchPointIndex]] = AgeSenescenceValue;
						}
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::AgeAbscissionRetention:
			{
				const PV::FBranchPointsAttributeConstView               BranchPointsAttribute         = PV::FBranchPointsAttribute::FindAttribute(Collection);
				const PV::FBudLateralMeristemAttributeConstView         BudLateralMeristemAttribute   = PV::FBudLateralMeristemAttribute::FindAttribute(Collection);
				const PV::FDetailAbscissionSenescenseAttributeConstView AbscissionSenescenseAttribute = PV::FDetailAbscissionSenescenseAttribute::FindAttribute(Collection);
				const PV::FDetailLateralElongationAttributeConstView    LateralElongationAttribute    = PV::FDetailLateralElongationAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BranchPointsAttribute, BudLateralMeristemAttribute, AbscissionSenescenseAttribute, LateralElongationAttribute))
				{
					VisualizationValues.SetNum(BudLateralMeristemAttribute.Num());
					const float AgeRetention    = AbscissionSenescenseAttribute[0].AgeScaleRetention;
					const float LateralElongation = LateralElongationAttribute[0].Elongation;

					for (int32 BranchIndex = 0; BranchIndex < BranchPointsAttribute.Num(); ++BranchIndex)
					{
						const TArray<int32>& BranchPoints = BranchPointsAttribute[BranchIndex];
						for (const int32 BranchPointIndex : BranchPoints)
						{
							const float LateralMeristem = BudLateralMeristemAttribute[BranchPointIndex].LateralMeristem;
							const float AgeRetentionThreshold = (LateralElongation * 100.0f) * (1 - AgeRetention);
							const float AgeRetentionValue = FMath::GetMappedRangeValueUnclamped(
								FVector2f{0.0f, AgeRetentionThreshold},
								FVector2f{0.0f, 1.0f},
								LateralMeristem
							);
							VisualizationValues[BranchPointIndex] = AgeRetentionValue;
						}
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::Apical:
			{
				const PV::FBudHormoneLevelsAttributeConstView BudHormoneLevelsAttribute = PV::FBudHormoneLevelsAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BudHormoneLevelsAttribute))
				{
					VisualizationValues.SetNum(BudHormoneLevelsAttribute.Num());
					for (int32 Index = 0; Index < BudHormoneLevelsAttribute.Num(); ++Index)
					{
						VisualizationValues[Index] = BudHormoneLevelsAttribute[Index].Apical;
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::Auxin:
			{
				const PV::FBudHormoneLevelsAttributeConstView BudHormoneLevelsAttribute = PV::FBudHormoneLevelsAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BudHormoneLevelsAttribute))
				{
					VisualizationValues.SetNum(BudHormoneLevelsAttribute.Num());
					for (int32 Index = 0; Index < BudHormoneLevelsAttribute.Num(); ++Index)
					{
						VisualizationValues[Index] = BudHormoneLevelsAttribute[Index].Axillary;
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::Radical:
			{
				const PV::FBudHormoneLevelsAttributeConstView BudHormoneLevelsAttribute = PV::FBudHormoneLevelsAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BudHormoneLevelsAttribute))
				{
					VisualizationValues.SetNum(BudHormoneLevelsAttribute.Num());
					for (int32 Index = 0; Index < BudHormoneLevelsAttribute.Num(); ++Index)
					{
						VisualizationValues[Index] = BudHormoneLevelsAttribute[Index].Radical;
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::Ethylene:
			{
				const PV::FBudHormoneLevelsAttributeConstView BudHormoneLevelsAttribute = PV::FBudHormoneLevelsAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BudHormoneLevelsAttribute))
				{
					VisualizationValues.SetNum(BudHormoneLevelsAttribute.Num());
					for (int32 Index = 0; Index < BudHormoneLevelsAttribute.Num(); ++Index)
					{
						VisualizationValues[Index] = BudHormoneLevelsAttribute[Index].Ethylene;
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::AuxinRetention:
			{
				const PV::FBudHormoneLevelsAttributeConstView BudHormoneLevelsAttribute = PV::FBudHormoneLevelsAttribute::FindAttribute(Collection);
				const PV::FDetailLeafGrowthAttributeConstView LeafGrowthAttribute       = PV::FDetailLeafGrowthAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BudHormoneLevelsAttribute, LeafGrowthAttribute))
				{
					VisualizationValues.SetNum(BudHormoneLevelsAttribute.Num());
					const float AuxinRetention = LeafGrowthAttribute[0].EthyleneThreshold;

					for (int32 Index = 0; Index < BudHormoneLevelsAttribute.Num(); ++Index)
					{
						const PV::FBudHormoneLevelsConstView HormoneLevels = BudHormoneLevelsAttribute[Index];
						const float EthyleneLevel = FMath::Clamp(HormoneLevels.Ethylene, 0.0f, 1.0f);
						const float ApicalAuxin = 1.0f - FMath::Lerp(EthyleneLevel, 0, HormoneLevels.Apical);
						VisualizationValues[Index] = FMath::Lerp(0, ApicalAuxin, AuxinRetention);
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::Cytokinin:
			{
				const PV::FBudHormoneLevelsAttributeConstView BudHormoneLevelsAttribute = PV::FBudHormoneLevelsAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(BudHormoneLevelsAttribute))
				{
					VisualizationValues.SetNum(BudHormoneLevelsAttribute.Num());
					for (int32 Index = 0; Index < BudHormoneLevelsAttribute.Num(); ++Index)
					{
						VisualizationValues[Index] = BudHormoneLevelsAttribute[Index].Cytokinin;
					}
				}
				break;
			}
		case ESkeletonVisualizationModes::BranchGeneration:
			{
				const PV::FPointPositionAttributeConstView      PointPositionAttribute      = PV::FPointPositionAttribute::FindAttribute(Collection);
				const PV::FBranchPointsAttributeConstView       BranchPointsAttribute       = PV::FBranchPointsAttribute::FindAttribute(Collection);
				const PV::FBranchParentNumberAttributeConstView BranchParentNumberAttribute = PV::FBranchParentNumberAttribute::FindAttribute(Collection);
				const PV::FBranchNumberAttributeConstView       BranchNumberAttribute       = PV::FBranchNumberAttribute::FindAttribute(Collection);
				const PV::FBudDevelopmentAttributeConstView     BudDevelopmentAttribute     = PV::FBudDevelopmentAttribute::FindAttribute(Collection);
				if (PV::ValidateAttributeCollection(
					PointPositionAttribute, 
					BranchPointsAttribute, 
					BranchParentNumberAttribute, 
					BranchNumberAttribute, 
					BudDevelopmentAttribute
				))
				{
					int32 MaxGeneration = 1;
					for (int32 i = 0; i < BudDevelopmentAttribute.Num(); ++i)
					{
						MaxGeneration = FMath::Max(MaxGeneration, BudDevelopmentAttribute[i].Generation);
					}

					VisualizationValues.SetNum(PointPositionAttribute.Num());

					for (int32 PointIndex = 0; PointIndex < BudDevelopmentAttribute.Num(); ++PointIndex)
					{
						const int32 GenerationNumber = BudDevelopmentAttribute[PointIndex].Generation;
						VisualizationValues[PointIndex] = (float)GenerationNumber / MaxGeneration;
					}
				}
				break;
			}
		default:
			{
				break;
			}
		}
		
		return VisualizationValues;
	}

	void FTreeFacade::GatherChildBranches(const FBranchFacade& InBranchFacade, const int InParentIndex, TArray<int32>& OutBranchesToRemove)
	{
		const TArray<int32>& BranchChildren = InBranchFacade.GetChildren(InParentIndex);
		const TManagedArray<int32>& BranchNumbers = InBranchFacade.GetBranchNumbers();
		
		for (const int32& BranchNumber : BranchChildren)
		{
			const int32 BranchIndex = BranchNumbers.Find(BranchNumber);
			
			if (BranchIndex != INDEX_NONE && !OutBranchesToRemove.Contains(BranchIndex))
			{
				OutBranchesToRemove.Add(BranchIndex);
			}

			GatherChildBranches(InBranchFacade, BranchIndex, OutBranchesToRemove);
		}
	}
}
