// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearch/Chooser/PoseSearchChooserColumnMapping.h"
#include "PoseSearch/Chooser/PoseSearchChooserColumn.h"

namespace UE::PoseSearch
{
	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
#if WITH_EDITOR
	UObject* GetReferencedObject(const UChooserTable* Chooser, int32 RowIndex)
	{
		const FInstancedStruct& Result = GetResult(Chooser, RowIndex);
		if (Result.IsValid())
		{
			return Result.Get<FObjectChooserBase>().GetReferencedObject();
		}
		return nullptr;
	}

	const UChooserTable* GetChooser(const FPoseSearchColumn* PoseSearchColumn)
	{
		return PoseSearchColumn->GetChooser();
	}
#endif // WITH_EDITOR

	void UpdateMapping(FPoseSearchColumn* PoseSearchColumn, const FMapping& NewMapping)
	{
		PoseSearchColumn->UpdateMapping(NewMapping);
	}

	const FPoseSearchDatabaseAnimationAsset& GetDatabaseAnimationAsset(const FPoseSearchColumn* PoseSearchColumn, int32 RowIndex)
	{
		return PoseSearchColumn->GetRowValue(RowIndex).Data;
	}

#if WITH_EDITORONLY_DATA
	FPoseSearchDatabaseAnimationAsset& EditDatabaseAnimationAsset(FPoseSearchColumn* PoseSearchColumn, int32 RowIndex)
	{
		return PoseSearchColumn->EditRowValue(RowIndex).Data;
	}
#endif //WITH_EDITORONLY_DATA

	UPoseSearchDatabase* GetDatabase(FPoseSearchColumn* PoseSearchColumn, int32 RowIndex)
	{
		return PoseSearchColumn->GetRowValue(RowIndex).Database;
	}

	bool IsDisabled(const FPoseSearchColumn* PoseSearchColumn)
	{
#if WITH_EDITORONLY_DATA
		return PoseSearchColumn->bDisabled;
#else
		return false;
#endif // WITH_EDITORONLY_DATA
	}

	const FInstancedStruct& GetResult(const UChooserTable* Chooser, int32 RowIndex)
	{
		check(Chooser);

#if WITH_EDITORONLY_DATA
		if (!Chooser->IsCookedData())
		{
			if (Chooser->ResultsStructs.IsValidIndex(RowIndex))
			{
				return Chooser->ResultsStructs[RowIndex];
			}
			return Chooser->FallbackResult;
		}
#endif // WITH_EDITORONLY_DATA
		
		if (Chooser->CookedResults.IsValidIndex(RowIndex))
		{
			return Chooser->CookedResults[RowIndex];
		}
		return Chooser->FallbackResult;
	}

	void ProcessResultsStruct(const FInstancedStruct& ResultsStruct, const UChooserTable* Chooser, int32 RowIndex, FVisitedChoosers& VisitedChoosers, const FPoseSearchColumnPtrs& PoseSearchColumnPtrs, const FProcessRow& ProcessRow)
	{
		if (ResultsStruct.IsValid())
		{
			if (const FNestedChooser* NestedChooser = ResultsStruct.GetPtr<FNestedChooser>())
			{
				if (NestedChooser->Chooser)
				{
					IterateChooserRows(NestedChooser->Chooser, VisitedChoosers, ProcessRow);
				}
			}
			else
			{
				ProcessRow(ResultsStruct, Chooser, RowIndex, PoseSearchColumnPtrs);
			}
		}
	}

	static const TArray<FInstancedStruct>& GetResults(TNotNull<const UChooserTable*> Chooser)
	{
#if WITH_EDITORONLY_DATA
		if (!Chooser->IsCookedData())
		{
			return Chooser->ResultsStructs;
		}
#endif // WITH_EDITORONLY_DATA
		return Chooser->CookedResults;
	}

	static void CollectPoseSearchColumns(UChooserTable* Chooser, FPoseSearchColumnPtrs& OutPoseSearchColumnPtrs)
	{
		const int32 NumRows = GetResults(Chooser).Num();
		for (FInstancedStruct& ColumnData : Chooser->ColumnsStructs)
		{
			if (FPoseSearchColumn* PoseSearchColumn = ColumnData.GetMutablePtr<FPoseSearchColumn>())
			{
				// adding only columns that has already been upgraded / correcly set up
				if (NumRows == PoseSearchColumn->GetNumRows())
				{
#if WITH_EDITOR
					// making sure Initialize has been called on PoseSearchColumn
					ensure(PoseSearchColumn->GetChooser());
#endif // WITH_EDITOR
					OutPoseSearchColumnPtrs.Add(PoseSearchColumn);
				}
				else
				{
					UE_LOGF(LogPoseSearch, Log, "CollectPoseSearchColumns - Mismatch between PoseSearchColumn NumRows (%d) and Chooser '%ls' NumRows (%d)", PoseSearchColumn->GetNumRows(), *Chooser->GetName(), NumRows);
				}
			}
		}
	}

	void CollectPoseSearchColumnsRecursive(UChooserTable* Chooser, FVisitedChoosers& VisitedChoosers, FPoseSearchColumnPtrs& OutPoseSearchColumnPtrs)
	{
		if (!Chooser)
		{
			return;
		}

		bool bAlreadyVisited = false;
		VisitedChoosers.Add(Chooser, &bAlreadyVisited);
		if (bAlreadyVisited)
		{
			return;
		}

		CollectPoseSearchColumns(Chooser, OutPoseSearchColumnPtrs);

		// descending into the nested choosers referenced by disabled rows as well: every column of the tree holds a copy of
		// the same whole tree FMapping, so they all need to be kept in sync, even the ones currently not being evaluated
		for (const FInstancedStruct& ResultsStruct : GetResults(Chooser))
		{
			if (const FNestedChooser* NestedChooser = ResultsStruct.GetPtr<FNestedChooser>())
			{
				CollectPoseSearchColumnsRecursive(NestedChooser->Chooser, VisitedChoosers, OutPoseSearchColumnPtrs);
			}
		}

		if (const FNestedChooser* NestedChooser = Chooser->FallbackResult.GetPtr<FNestedChooser>())
		{
			CollectPoseSearchColumnsRecursive(NestedChooser->Chooser, VisitedChoosers, OutPoseSearchColumnPtrs);
		}
	}

	void IterateChooserRows(UChooserTable* Chooser, FVisitedChoosers& VisitedChoosers, const FProcessRow& ProcessRow)
	{
		if (!ensure(Chooser))
		{
			return;
		}

		bool bAlreadyVisited = false;
		VisitedChoosers.Add(Chooser, &bAlreadyVisited);
		if (bAlreadyVisited)
		{
			return;
		}

		FPoseSearchColumnPtrs PoseSearchColumnPtrs;
		CollectPoseSearchColumns(Chooser, PoseSearchColumnPtrs);

#if WITH_EDITORONLY_DATA
		if (!Chooser->IsCookedData())
		{
			for (int32 ResultIndex = 0; ResultIndex < Chooser->ResultsStructs.Num(); ++ResultIndex)
			{
				if (!Chooser->IsRowDisabled(ResultIndex))
				{
					ProcessResultsStruct(Chooser->ResultsStructs[ResultIndex], Chooser, ResultIndex, VisitedChoosers, PoseSearchColumnPtrs, ProcessRow);
				}
			}
		}
		else
#endif
		{
			for (int32 ResultIndex = 0; ResultIndex < Chooser->CookedResults.Num(); ++ResultIndex)
			{
				ProcessResultsStruct(Chooser->CookedResults[ResultIndex], Chooser, ResultIndex, VisitedChoosers, PoseSearchColumnPtrs, ProcessRow);
			}
		}

		if (Chooser->FallbackResult.IsValid())
		{
			ProcessResultsStruct(Chooser->FallbackResult, Chooser, ChooserColumn_SpecialIndex_Fallback, VisitedChoosers, PoseSearchColumnPtrs, ProcessRow);
		}
	}

	bool CheckConsistency(const UChooserTable* Chooser)
	{
		bool bSuccess = true;
#if WITH_EDITOR
		if (!Chooser)
		{
			bSuccess = false;
		}
		else if (!Chooser->GetRootChooser())
		{
			bSuccess = false;
		}
		else
		{
			FVisitedChoosers VisitedChoosers;
			IterateChooserRows(const_cast<UChooserTable*>(Chooser->GetRootChooser()), VisitedChoosers,
				[&bSuccess](const FInstancedStruct& ResultsStruct, const UChooserTable* Chooser, int32 RowIndex, const FPoseSearchColumnPtrs& PoseSearchColumnPtrs)
				{
					for (FPoseSearchColumn* PoseSearchColumnPtr : PoseSearchColumnPtrs)
					{
						if (UPoseSearchDatabase* Database = PoseSearchColumnPtr->GetRowValue(RowIndex).Database)
						{
							if (Database->GetOuter() != Chooser->GetRootChooser())
							{
								bSuccess = false;
							}
						}
					}
				});
		}
#endif // WITH_EDITOR
		return bSuccess;
	}

	FMapping* FindMapping(UChooserTable* Chooser)
	{
		if (Chooser)
		{
			for (FInstancedStruct& ColumnData : Chooser->ColumnsStructs)
			{
				if (FPoseSearchColumn* PoseSearchColumn = ColumnData.GetMutablePtr<FPoseSearchColumn>())
				{
					return &PoseSearchColumn->GetMapping();
				}
			}

#if WITH_EDITORONLY_DATA
			if (!Chooser->IsCookedData())
			{
				for (int32 ResultIndex = 0; ResultIndex < Chooser->ResultsStructs.Num(); ++ResultIndex)
				{
					if (!Chooser->IsRowDisabled(ResultIndex))
					{
						if (const FNestedChooser* NestedChooser = Chooser->ResultsStructs[ResultIndex].GetPtr<FNestedChooser>())
						{
							if (FMapping* Mapping = FindMapping(NestedChooser->Chooser))
							{
								return Mapping;
							}
						}
					}
				}
			}
			else
#endif
			{
				for (int32 ResultIndex = 0; ResultIndex < Chooser->CookedResults.Num(); ++ResultIndex)
				{
					if (const FNestedChooser* NestedChooser = Chooser->CookedResults[ResultIndex].GetPtr<FNestedChooser>())
					{
						if (FMapping* Mapping = FindMapping(NestedChooser->Chooser))
						{
							return Mapping;
						}
					}
				}
			}

			if (Chooser->FallbackResult.IsValid())
			{
				if (const FNestedChooser* NestedChooser = Chooser->FallbackResult.GetPtr<FNestedChooser>())
				{
					if (FMapping* Mapping = FindMapping(NestedChooser->Chooser))
					{
						return Mapping;
					}
				}
			}
		}

		return nullptr;
	}

	bool Validate(const FMapping& Mapping, UChooserTable* Chooser)
	{
		FMemMark Mark(FMemStack::Get());
		const FStackMapping StackMapping(Chooser);
		return Mapping.Equals(StackMapping);
	}
	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
} // namespace UE::PoseSearch
