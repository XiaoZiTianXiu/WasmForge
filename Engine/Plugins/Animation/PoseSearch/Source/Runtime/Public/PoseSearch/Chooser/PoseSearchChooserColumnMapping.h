// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "PoseSearch/PoseSearchDatabase.h"
#include "Chooser.h"

struct FPoseSearchColumn;

namespace UE::PoseSearch
{
	struct UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use") FTableCell
	{
		FPoseSearchColumn* Column = nullptr;
		int32 RowIndex = INDEX_NONE;

		bool operator == (const FTableCell& Other) const
		{
			return Column == Other.Column && RowIndex == Other.RowIndex;
		}
	};

	template <typename AllocatorType>
	struct UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use") TMapping
	{
	private:
		PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS

		template <typename T> friend struct TMapping;

		typedef TArray<FTableCell, AllocatorType> FTableCells;

		struct FDatabaseTableCells
		{
			FTableCells TableCells;
			UPoseSearchDatabase* Database = nullptr;
		};

		// most cases we only have one database, and at most few of them, so an array is more convinient than a map.
		// we can also easily template a single array allocator, without having to deal with two allocators, the set and the array
		TArray<FDatabaseTableCells, AllocatorType> Mapping;

		const FTableCells* Find(const UPoseSearchDatabase* Database) const;
		FTableCells& FindOrAdd(UPoseSearchDatabase* Database);

	public:
		explicit TMapping(UChooserTable* Chooser = nullptr);
		void Init(UChooserTable* Chooser);

		template <typename OtherAllocatorType>
		bool Equals(const TMapping<OtherAllocatorType>& Other) const
		{
			if (Mapping.Num() != Other.Mapping.Num())
			{
				return false;
			}

			for (int32 MappingIndex = 0; MappingIndex < Mapping.Num(); ++MappingIndex)
			{
				if (Mapping[MappingIndex].Database != Other.Mapping[MappingIndex].Database)
				{
					return false;
				}

				if (Mapping[MappingIndex].TableCells.Num() != Other.Mapping[MappingIndex].TableCells.Num())
				{
					return false;
				}

				for (int32 TableCellsIndex = 0; TableCellsIndex < Mapping[MappingIndex].TableCells.Num(); ++TableCellsIndex)
				{
					if (Mapping[MappingIndex].TableCells[TableCellsIndex] != Other.Mapping[MappingIndex].TableCells[TableCellsIndex])
					{
						return false;
					}
				}
			}

			return true;
		}
		PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

		int32 GetNumIndexesInDatabase(const UPoseSearchDatabase* Database) const;
		int32 FindIndexInDatabase(int32 RowIndex, const FPoseSearchColumn* Column, const UPoseSearchDatabase* Database) const;
		const FPoseSearchDatabaseAnimationAsset* FindDatabaseAnimationAsset(int32 IndexInDatabase, const UPoseSearchDatabase* Database) const;

#if WITH_EDITORONLY_DATA
		void SetAnimationAssetAt(const FPoseSearchDatabaseAnimationAsset& AnimationAsset, int32 IndexInDatabase, const UPoseSearchDatabase* Database);
#endif // WITH_EDITORONLY_DATA

		int32 GetRowIndex(int32 IndexInDatabase, const UPoseSearchDatabase* Database) const;
		static void ApplyMappingToAllColumns(UChooserTable* Chooser);
	};

	using FMapping UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use") = 
	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
		TMapping<FDefaultAllocator>;
	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
	using FStackMapping UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use") = 
	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
		TMapping<TMemStackAllocator<>>;
	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

#if WITH_EDITOR
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	UObject* GetReferencedObject(const UChooserTable* Chooser, int32 RowIndex);
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	const UChooserTable* GetChooser(const FPoseSearchColumn* PoseSearchColumn);
#endif // WITH_EDITOR

	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	void UpdateMapping(FPoseSearchColumn* PoseSearchColumn, const PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS FMapping PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS& NewMapping);
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	const FPoseSearchDatabaseAnimationAsset& GetDatabaseAnimationAsset(const FPoseSearchColumn* PoseSearchColumn, int32 RowIndex);
#if WITH_EDITORONLY_DATA
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	FPoseSearchDatabaseAnimationAsset& EditDatabaseAnimationAsset(FPoseSearchColumn* PoseSearchColumn, int32 RowIndex);
#endif //WITH_EDITORONLY_DATA
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	typedef TArray<FPoseSearchColumn*, TInlineAllocator<16>> FPoseSearchColumnPtrs;
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	typedef TSet<const UChooserTable*, DefaultKeyFuncs<const UChooserTable*>, TInlineSetAllocator<32>> FVisitedChoosers;
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	typedef TFunction<void(const FInstancedStruct& ResultsStruct, const UChooserTable* Chooser, int32 RowIndex, const PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS FPoseSearchColumnPtrs PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS & PoseSearchColumnPtrs)> FProcessRow;

	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	UPoseSearchDatabase* GetDatabase(FPoseSearchColumn* PoseSearchColumn, int32 RowIndex);
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	const FInstancedStruct& GetResult(const UChooserTable* Chooser, int32 RowIndex);
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	void IterateChooserRows(UChooserTable* Chooser, PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS FVisitedChoosers PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS & VisitedChoosers, const FProcessRow& ProcessRow);
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	void ProcessResultsStruct(const FInstancedStruct& ResultsStruct, const UChooserTable* Chooser, int32 RowIndex, PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS FVisitedChoosers PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS & VisitedChoosers, const PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS FPoseSearchColumnPtrs PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS & PoseSearchColumnPtrs, const FProcessRow& ProcessRow);
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	bool CheckConsistency(const UChooserTable* Chooser);

	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS FMapping PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS* FindMapping(UChooserTable* Chooser);
	UE_EXPERIMENTAL(5.8, "This feature might be removed without warning, not for production use")
	bool Validate(const PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS FMapping PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS & Mapping, UChooserTable* Chooser);

	UE_EXPERIMENTAL(6.0, "This feature might be removed without warning, not for production use")
	void CollectPoseSearchColumnsRecursive(UChooserTable* Chooser, PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS FVisitedChoosers PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS & VisitedChoosers, PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS FPoseSearchColumnPtrs PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS & OutPoseSearchColumnPtrs);
	UE_EXPERIMENTAL(6.0, "This feature might be removed without warning, not for production use")
	bool IsDisabled(const FPoseSearchColumn* PoseSearchColumn);

	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	template <typename AllocatorType>
	const TMapping<AllocatorType>::FTableCells* TMapping<AllocatorType>::Find(const UPoseSearchDatabase* Database) const
	{
		for (const FDatabaseTableCells& DatabaseTableCells : Mapping)
		{
			if (DatabaseTableCells.Database == Database)
			{
				return &DatabaseTableCells.TableCells;
			}
		}
		return nullptr;
	}

	template <typename AllocatorType>
	TMapping<AllocatorType>::FTableCells& TMapping<AllocatorType>::FindOrAdd(UPoseSearchDatabase* Database)
	{
		for (FDatabaseTableCells& DatabaseTableCells : Mapping)
		{
			if (DatabaseTableCells.Database == Database)
			{
				return DatabaseTableCells.TableCells;
			}
		}

		FDatabaseTableCells& NewDatabaseTableCells = Mapping.AddDefaulted_GetRef();
		NewDatabaseTableCells.Database = Database;
		return NewDatabaseTableCells.TableCells;
	}

	template <typename AllocatorType>
	TMapping<AllocatorType>::TMapping(UChooserTable* Chooser)
	{
		Init(Chooser);
	}

	template <typename AllocatorType>
	void TMapping<AllocatorType>::Init(UChooserTable* Chooser)
	{
		Mapping.Reset();

		if (Chooser)
		{
			UChooserTable* RootChooser = Chooser->GetRootChooser();
			check(RootChooser);

			FVisitedChoosers VisitedChoosers;
			IterateChooserRows(RootChooser, VisitedChoosers,
				[this](const FInstancedStruct& ResultsStruct, const UChooserTable* Chooser, int32 RowIndex, const FPoseSearchColumnPtrs& PoseSearchColumnPtrs)
				{
					for (FPoseSearchColumn* PoseSearchColumn : PoseSearchColumnPtrs)
					{
						// a disabled column is not evaluated and the cook strips it: its rows must not become database entries, or the index built
						// before the strip is offset against the mapping of the cooked chooser
						if (IsDisabled(PoseSearchColumn))
						{
							continue;
						}

						UPoseSearchDatabase* Database = GetDatabase(PoseSearchColumn, RowIndex);
						ensure(!Database || Database->GetOuter() == Chooser->GetRootChooser());

						FTableCells& TableCells = FindOrAdd(Database);
						FTableCell TableCell = { PoseSearchColumn, RowIndex };
						if (ensure(!TableCells.Contains(TableCell)))
						{
							TableCells.Add(TableCell);
						}
					}
				});
		}
	}

	template <typename AllocatorType>
	int32 TMapping<AllocatorType>::GetNumIndexesInDatabase(const UPoseSearchDatabase* Database) const
	{
		if (const FTableCells* TableCells = Find(Database))
		{
			return TableCells->Num();
		}
		return 0;
	}

	template <typename AllocatorType>
	int32 TMapping<AllocatorType>::FindIndexInDatabase(int32 RowIndex, const FPoseSearchColumn* Column, const UPoseSearchDatabase* Database) const
	{
		if (const FTableCells* TableCells = Find(Database))
		{
			for (int32 IndexInDatabase = 0; IndexInDatabase < TableCells->Num(); ++IndexInDatabase)
			{
				const FTableCell& TableCell = (*TableCells)[IndexInDatabase];
				if (TableCell.Column == Column && TableCell.RowIndex == RowIndex)
				{
					return IndexInDatabase;
				}
			}
		}
		return INDEX_NONE;
	}

	template <typename AllocatorType>
	const FPoseSearchDatabaseAnimationAsset* TMapping<AllocatorType>::FindDatabaseAnimationAsset(int32 IndexInDatabase, const UPoseSearchDatabase* Database) const
	{
		const FPoseSearchDatabaseAnimationAsset* DatabaseAnimationAsset = nullptr;
		if (ensure(IndexInDatabase >= 0 && Database))
		{
			if (const FTableCells* TableCells = Find(Database))
			{
				if (TableCells->IsValidIndex(IndexInDatabase))
				{
					const FTableCell& TableCell = (*TableCells)[IndexInDatabase];
					DatabaseAnimationAsset = &GetDatabaseAnimationAsset(TableCell.Column, TableCell.RowIndex);
#if WITH_EDITOR
					if (DatabaseAnimationAsset)
					{
						if (const UChooserTable* Chooser = GetChooser(TableCell.Column))
						{
							if (!ensure(GetReferencedObject(Chooser, TableCell.RowIndex) == DatabaseAnimationAsset->AnimAsset))
							{
								UE_LOGF(LogPoseSearch, Error, "TMapping::FindDatabaseAnimationAsset - Mismatch between chooser table '%ls' with root '%ls' and Database '%ls' for row %d", *Chooser->GetName(), *Chooser->GetRootChooser()->GetName(), *Database->GetName(), TableCell.RowIndex);
							}
						}
					}
#endif // WITH_EDITOR
				}
			}
		}
		return DatabaseAnimationAsset;
	}

#if WITH_EDITORONLY_DATA
	template <typename AllocatorType>
	void TMapping<AllocatorType>::SetAnimationAssetAt(const FPoseSearchDatabaseAnimationAsset& AnimationAsset, int32 IndexInDatabase, const UPoseSearchDatabase* Database)
	{
		if (ensure(IndexInDatabase >= 0 && Database))
		{
			if (const FTableCells* TableCells = Find(Database))
			{
				if (TableCells->IsValidIndex(IndexInDatabase))
				{
					const FTableCell& TableCell = (*TableCells)[IndexInDatabase];

					FPoseSearchDatabaseAnimationAsset& DatabaseAnimationAsset = EditDatabaseAnimationAsset(TableCell.Column, TableCell.RowIndex);
					DatabaseAnimationAsset = AnimationAsset;
					// enforcing RowValue.Data.AnimAsset to be equal to ReferencedObject
					DatabaseAnimationAsset.AnimAsset = GetReferencedObject(GetChooser(TableCell.Column), TableCell.RowIndex);
				}
			}
		}
	}
#endif // WITH_EDITORONLY_DATA

	template <typename AllocatorType>
	int32 TMapping<AllocatorType>::GetRowIndex(int32 IndexInDatabase, const UPoseSearchDatabase* Database) const
	{
		if (ensure(IndexInDatabase >= 0 && Database))
		{
			if (const FTableCells* TableCells = Find(Database))
			{
				if (IndexInDatabase < TableCells->Num())
				{
					return (*TableCells)[IndexInDatabase].RowIndex;
				}
			}
		}
		ensure(false);
		return INDEX_NONE;
	}

	template <typename AllocatorType>
	void TMapping<AllocatorType>::ApplyMappingToAllColumns(UChooserTable* Chooser)
	{
		if (ensure(Chooser))
		{
			UChooserTable* RootChooser = Chooser->GetRootChooser();
			check(RootChooser);

			FVisitedChoosers VisitedChoosers;
			FPoseSearchColumnPtrs PoseSearchColumnPtrs;
			CollectPoseSearchColumnsRecursive(RootChooser, VisitedChoosers, PoseSearchColumnPtrs);

			// called for every edited UChooserTable in the editor, so choosers without pose search columns must not pay for the mapping
			if (!PoseSearchColumnPtrs.IsEmpty())
			{
				const TMapping<AllocatorType> NewMapping(RootChooser);
				for (FPoseSearchColumn* PoseSearchColumn : PoseSearchColumnPtrs)
				{
					UpdateMapping(PoseSearchColumn, NewMapping);
				}
			}
		}
	}
	
	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

} // namespace UE::PoseSearch
