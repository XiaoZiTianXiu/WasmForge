// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/PropertySetViews.h"

#include "Containers/Array.h"
#include "Elements/Columns/TypedElementCompatibilityColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "InteractiveTool.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Tools/PropertyOverrideRegistry.h"
#include "Tools/PropertySetTedsTypes.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"

namespace UE::ModelessTools
{

namespace
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	static const FName MetaTagModelingQuickSettings = FName(TEXT("ModelingQuickSettings"));

	/**
	 * Parse a property's meta=(ModelingQuickSettings) value as an integer sort
	 * priority. Properties with no numeric value default to MAX_int32 so they
	 * sort to the trailing edge of the QS bar.
	 */
	int32 GetQuickSettingsPriority(const FProperty* Property)
	{
		int32 Priority = MAX_int32;
#if WITH_EDITORONLY_DATA
		if (Property->HasMetaData(MetaTagModelingQuickSettings))
		{
			const FString& Value = Property->GetMetaData(MetaTagModelingQuickSettings);
			if (!Value.IsEmpty())
			{
				LexTryParseString(Priority, *Value);
			}
		}
#endif
		return Priority;
	}

	/**
	 * Walk the UStruct for properties tagged with meta=(ModelingQuickSettings)
	 * and collect their FNames sorted by ascending priority. Untagged-priority
	 * entries default to MAX_int32 so they sort to the trailing edge of the
	 * QS bar.
	 */
	void CollectQuickSettingProperties(const UStruct* Struct, TArray<FName>& OutNames)
	{
		if (Struct == nullptr)
		{
			return;
		}
#if WITH_EDITORONLY_DATA
		struct FEntry
		{
			FName Name;
			int32 Priority = 0;
			int32 DeclarationIndex = 0;
		};
		TArray<FEntry> Entries;
		int32 NextIndex = 0;
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			const FProperty* Property = *It;
			if (Property == nullptr)
			{
				continue;
			}
			if (!Property->HasMetaData(MetaTagModelingQuickSettings))
			{
				continue;
			}
			Entries.Add(FEntry{ Property->GetFName(), GetQuickSettingsPriority(Property), NextIndex++ });
		}
		Entries.StableSort([](const FEntry& A, const FEntry& B)
		{
			if (A.Priority != B.Priority)
			{
				return A.Priority < B.Priority;
			}
			return A.DeclarationIndex < B.DeclarationIndex;
		});
		OutNames.Reserve(OutNames.Num() + Entries.Num());
		for (const FEntry& Entry : Entries)
		{
			OutNames.Add(Entry.Name);
		}
#endif
	}

	/** Snapshot the override registry's entries for a class-chain into the row column. */
	void MergeOverrideRegistryEntries(
		FPropertyOverrideMapColumn& Out,
		const UClass* OwnerClass,
		FName Purpose)
	{
		const FPropertyOverrideRegistry& Registry = FPropertyOverrideRegistry::Get();
		const TArray<TPair<FName, FPropertyOverrideRegistry::FGenerator>> Entries =
			Registry.CollectForClassChain(OwnerClass, Purpose);
		for (const TPair<FName, FPropertyOverrideRegistry::FGenerator>& Entry : Entries)
		{
			if (!Out.Generators.Contains(Entry.Key))
			{
				Out.Generators.Add(Entry.Key, Entry.Value);
			}
		}
	}

	TArray<RowHandle> GatherTaggedRows(ICoreProvider& Storage)
	{
		TArray<RowHandle> Result;
		const QueryHandle Query = GetEnumerateRowsQuery(Storage);
		if (Query == InvalidQueryHandle)
		{
			return Result;
		}
		Storage.RunQuery(Query, CreateDirectQueryCallbackBinding(
			[&Result](IDirectQueryContext& Context, const RowHandle* Rows)
			{
				const int32 Count = static_cast<int32>(Context.GetRowCount());
				Result.Reserve(Result.Num() + Count);
				for (int32 Index = 0; Index < Count; ++Index)
				{
					Result.Add(Rows[Index]);
				}
			}));
		return Result;
	}

	/** Look up an override for QS-bar dispatch. Class-chain walk; most-derived wins. */
	TOptional<FPropertyOverrideMapColumn::FGenerator> FindQSOverride(
		const FPropertyOverrideMapColumn& Map, const UClass* OwnerClass, FName PropertyName)
	{
		for (const UClass* Cls = OwnerClass; Cls != nullptr; Cls = Cls->GetSuperClass())
		{
			const FName Key = FPropertyOverrideRegistry::ComposeKey(
				Cls->GetFName(), PropertyName, PurposeNames::QS);
			if (const FPropertyOverrideMapColumn::FGenerator* Found = Map.Generators.Find(Key))
			{
				return *Found;
			}
		}
		return {};
	}
}

QueryHandle GetEnumerateRowsQuery(ICoreProvider& Storage)
{
	using namespace UE::Editor::DataStorage::Queries;

	static QueryHandle Cached = InvalidQueryHandle;
	if (Cached == InvalidQueryHandle)
	{
		Cached = Storage.RegisterQuery(
			Select()
			.Where()
				.All<FPropertySetObjectTag>()
			.Compile());
	}
	return Cached;
}

FOnModelessQuickSettingsListChanged& OnQuickSettingsListChanged()
{
	static FOnModelessQuickSettingsListChanged Instance;
	return Instance;
}

void PopulatePropertySetRow(ICoreProvider& Storage, RowHandle Row, UObject* PropertySet, UInteractiveTool* OwnerTool)
{
	if (Row == InvalidRowHandle || PropertySet == nullptr)
	{
		return;
	}
	const UClass* OwnerClass = PropertySet->GetClass();
	if (OwnerClass == nullptr)
	{
		return;
	}

	/** UObject column first so any future tag-add observer sees a populated row. */
	Storage.AddColumn(Row, FTypedElementUObjectColumn{ .Object = PropertySet });

	{
		FOwnerToolColumn ToolColumn;
		ToolColumn.Tool = OwnerTool;
		Storage.AddColumn(Row, MoveTemp(ToolColumn));
	}

	{
		FQuickSettingsPropertyListColumn QSList;
		CollectQuickSettingProperties(OwnerClass, QSList.PropertyNames);
		Storage.AddColumn(Row, MoveTemp(QSList));
	}

	{
		FPropertyOverrideMapColumn OverrideMap;
		MergeOverrideRegistryEntries(OverrideMap, OwnerClass, PurposeNames::Full);
		MergeOverrideRegistryEntries(OverrideMap, OwnerClass, PurposeNames::Sectioned);
		MergeOverrideRegistryEntries(OverrideMap, OwnerClass, PurposeNames::QS);
		Storage.AddColumn(Row, MoveTemp(OverrideMap));
	}

	/** Tag last by convention -- preserves the "tag-add fires with all data present" invariant. */
	Storage.AddColumn(Row, FPropertySetObjectTag::StaticStruct());

	OnQuickSettingsListChanged().Broadcast();
}

TSharedRef<SWidget> MakeQuickSettingsView(ICoreProvider& Storage)
{
	const TArray<RowHandle> Rows = GatherTaggedRows(Storage);

	/**
	 * Cross-row priority bucketing. Mirror mesh terrain's CollectTaggedWidgetsRecursive:
	 * walk every QS-tagged property across all rows and emit in single ascending
	 * priority order. High-priority gizmo bools land at the trailing edge of the
	 * full bar regardless of which property set they came from.
	 */
	struct FQSEntry
	{
		FProperty* Property = nullptr;
		UObject* PropertySet = nullptr;
		TWeakObjectPtr<UInteractiveTool> OwnerTool;
		const FPropertyOverrideMapColumn* Overrides = nullptr;
		int32 Priority = MAX_int32;
		int32 RowOrder = 0;
		int32 WithinRowOrder = 0;
	};

	TArray<FQSEntry> All;

	int32 RowIndex = 0;
	for (RowHandle Row : Rows)
	{
		FTypedElementUObjectColumn* ObjectColumn = Storage.GetColumn<FTypedElementUObjectColumn>(Row);
		UObject* PropertySet = ObjectColumn ? ObjectColumn->Object.Get() : nullptr;
		if (PropertySet == nullptr)
		{
			++RowIndex;
			continue;
		}

		TWeakObjectPtr<UInteractiveTool> OwnerTool;
		if (FOwnerToolColumn* ToolColumn = Storage.GetColumn<FOwnerToolColumn>(Row))
		{
			OwnerTool = ToolColumn->Tool;
		}
		const FPropertyOverrideMapColumn* Overrides = Storage.GetColumn<FPropertyOverrideMapColumn>(Row);
		const FQuickSettingsPropertyListColumn* QuickSettings = Storage.GetColumn<FQuickSettingsPropertyListColumn>(Row);
		if (QuickSettings == nullptr)
		{
			++RowIndex;
			continue;
		}

		int32 WithinRowIndex = 0;
		for (FName PropertyName : QuickSettings->PropertyNames)
		{
			FProperty* Property = FindFProperty<FProperty>(PropertySet->GetClass(), PropertyName);
			if (Property == nullptr)
			{
				continue;
			}

			FQSEntry Entry;
			Entry.Property = Property;
			Entry.PropertySet = PropertySet;
			Entry.OwnerTool = OwnerTool;
			Entry.Overrides = Overrides;
			Entry.Priority = GetQuickSettingsPriority(Property);
			Entry.RowOrder = RowIndex;
			Entry.WithinRowOrder = WithinRowIndex++;
			All.Add(Entry);
		}
		++RowIndex;
	}

	All.StableSort([](const FQSEntry& A, const FQSEntry& B)
	{
		if (A.Priority != B.Priority)
		{
			return A.Priority < B.Priority;
		}
		if (A.RowOrder != B.RowOrder)
		{
			return A.RowOrder < B.RowOrder;
		}
		return A.WithinRowOrder < B.WithinRowOrder;
	});

	TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);

	for (const FQSEntry& Entry : All)
	{
		if (Entry.PropertySet == nullptr || Entry.Property == nullptr || Entry.Overrides == nullptr)
		{
			continue;
		}
		TOptional<FPropertyOverrideMapColumn::FGenerator> Override =
			FindQSOverride(*Entry.Overrides, Entry.PropertySet->GetClass(), Entry.Property->GetFName());
		if (!Override.IsSet())
		{
			/**
			 * The QS bar is opt-in via the override registry: properties that
			 * mark themselves with meta=(ModelingQuickSettings) but have no
			 * registered QS-purpose override are skipped. Falling through to a
			 * default IPropertyRowGenerator widget would add a label+value row
			 * to the horizontal bar, which is the wrong shape for this surface.
			 */
			continue;
		}
		TOptional<FModelessPropertyOverride> Result = (*Override)(Entry.PropertySet, Entry.OwnerTool.Get());
		if (!Result.IsSet())
		{
			continue;
		}

		Box->AddSlot()
			.AutoWidth()
			.Padding(2.f, 0.f)
			[
				Result->Widget
			];
	}

	return Box;
}

}
