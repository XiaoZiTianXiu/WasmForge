// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TypedElementMementoSystem.h"

#include "DataStorage/Debug/Log.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "GlobalLock.h"
#include "Memento/TypedElementMementoTranslators.h"
#include "TypedElementMementoRowTypes.h"
#include "TypedElementDatabase.h"

namespace UE::Editor::DataStorage
{
	FMementoSystem::FMementoSystem(ICoreProvider& InDataStorage, FTableManager& TableManager)
		: DataStorage(InDataStorage)
	{
		FScopedExclusiveLock Lock(EGlobalLockScope::Public);

		// Register tables that will be used by reinstancing
		MementoRowBaseTable = TableManager.Register({ FTypedElementMementoTag::StaticStruct() }, TEXT("MementoRowBaseTable"));

		// Discover all MementoTranslators
		{
			constexpr bool bIncludeDerived = true;
			constexpr EObjectFlags ExcludeFlags = EObjectFlags::RF_NoFlags;
			ForEachObjectOfClass(UTedsMementoTranslatorBase::StaticClass(),
				[this](UObject* Object)
				{
					const UTedsMementoTranslatorBase* TranslatorCandidate = Cast<UTedsMementoTranslatorBase>(Object);
					// Exclude abstract classes
					if (TranslatorCandidate->GetClass()->GetClassFlags() & EClassFlags::CLASS_Abstract)
					{
						return;
					}
					MementoTranslators.Add(TranslatorCandidate);
				},
				bIncludeDerived, ExcludeFlags);
		}
	}

	RowHandle FMementoSystem::CreateMemento(RowHandle SourceRow)
	{
		FScopedSharedLock Lock(EGlobalLockScope::Public);

		RowHandle MementoRow = DataStorage.AddRow(MementoRowBaseTable);
		CreateMementoInternal(MementoRow, SourceRow);
		return MementoRow;
	}

	void FMementoSystem::CreateMemento(RowHandle ReservedMementoRow, RowHandle SourceRow)
	{
		FScopedSharedLock Lock(EGlobalLockScope::Public);
	
		DataStorage.AddRow(ReservedMementoRow, MementoRowBaseTable);
		CreateMementoInternal(ReservedMementoRow, SourceRow);
	}

	void FMementoSystem::CreateMementoInternal(RowHandle MementoRow, RowHandle SourceRow)
	{	
		for (const UTedsMementoTranslatorBase* Translator : MementoTranslators)
		{
			if (void* SourceColumn = DataStorage.GetColumnData(SourceRow, Translator->GetColumnType()))
			{
				const UScriptStruct* MementoType = Translator->GetMementoType();
				DataStorage.AddColumnData(MementoRow, MementoType,
					[Translator, SourceColumn](void* MementoColumn, const UScriptStruct& ColumnType)
					{
						ColumnType.InitializeStruct(MementoColumn);
						FScopedSharedLock Lock(EGlobalLockScope::Public);
						Translator->TranslateColumnToMemento(SourceColumn, MementoColumn);
					},
					[](const UScriptStruct& ColumnType, void* Destination, void* Source)
					{
						ColumnType.CopyScriptStruct(Destination, Source);
					});

				UE_LOGF(LogEditorDataStorage, VeryVerbose,
					"Column->Memento: %llu -> %llu", SourceRow, MementoRow);
			}
		}
	}

	void FMementoSystem::RestoreMemento(RowHandle MementoRow, RowHandle TargetRow)
	{
		FScopedSharedLock Lock(EGlobalLockScope::Public);

		for (const UTedsMementoTranslatorBase* Translator : MementoTranslators)
		{
			if (void* MementoColumn = DataStorage.GetColumnData(MementoRow, Translator->GetMementoType()))
			{
				const UScriptStruct* TargetType = Translator->GetColumnType();
				DataStorage.AddColumnData(TargetRow, TargetType,
					[Translator, MementoColumn](void* TargetColumn, const UScriptStruct& ColumnType)
					{
						ColumnType.InitializeStruct(TargetColumn);
						FScopedSharedLock Lock(EGlobalLockScope::Public);
						Translator->TranslateMementoToColumn(MementoColumn, TargetColumn);
					},
					[](const UScriptStruct& ColumnType, void* Destination, void* Source)
					{
						ColumnType.CopyScriptStruct(Destination, Source);
					});
				
				if (const UScriptStruct* Tag = Translator->GetColumnToAddOnRestore())
				{
					DataStorage.AddColumn(TargetRow, Tag);
				}

				UE_LOGF(LogEditorDataStorage, VeryVerbose, 
					"Memento->Column: %llu -> %llu", MementoRow, TargetRow);
			}
		}
	}

	void FMementoSystem::DestroyMemento(RowHandle MementoRow)
	{
		// No need to lock this as no internal data is used.

		const bool bAvailable = DataStorage.IsRowAvailable(MementoRow);
		const bool bHasTag = bAvailable && DataStorage.HasColumns<FTypedElementMementoTag>(MementoRow);
		if (!ensureMsgf(bAvailable && bHasTag,
			TEXT("DestroyMemento: row %llu is %s%s."),
			MementoRow,
			bAvailable ? TEXT("available") : TEXT("NOT available"),
			bAvailable && !bHasTag ? TEXT(", missing FTypedElementMementoTag") : TEXT("")))
		{
			if (bAvailable)
			{
				FString ColumnList;
				DataStorage.ListColumns(MementoRow, [&ColumnList](const UScriptStruct& Column)
				{
					if (!ColumnList.IsEmpty()) { ColumnList += TEXT(", "); }
					ColumnList += Column.GetName();
				});
				UE_LOG(LogEditorDataStorage, Warning,
					TEXT("DestroyMemento: row %llu columns: [%s]"), MementoRow, *ColumnList);
			}
			return;
		}
		DataStorage.RemoveRow(MementoRow);
	}
} // namespace UE::Editor::DataStorage
