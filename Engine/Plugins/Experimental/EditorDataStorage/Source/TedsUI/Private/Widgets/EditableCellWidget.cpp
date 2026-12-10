// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/EditableCellWidget.h"

#include "Elements/Columns/TypedElementMiscColumns.h"
#include "Elements/Columns/TypedElementTypeInfoColumns.h"
#include "Elements/Framework/TypedElementMetaData.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "ISinglePropertyView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "TedsColumnStructProvider.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EditableCellWidget)

FEditableCellWidgetConstructor::FEditableCellWidgetConstructor()
	: Super()
{
}

TSharedPtr<SWidget> FEditableCellWidgetConstructor::CreateWidget(UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow, UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	if (FTypedElementScriptStructTypeInfoColumn* TypeInfoColumn = DataStorage->GetColumn<FTypedElementScriptStructTypeInfoColumn>(WidgetRow))
	{
		TWeakObjectPtr<const UScriptStruct> ColumnTypeInfo = TypeInfoColumn->TypeInfo;

		if (ColumnTypeInfo.IsValid())
		{
			MatchedColumn = FConditions(TColumn(ColumnTypeInfo)).Compile(FEditorStorageQueryConditionCompileContext(DataStorage));

			bool bEditable = false;

			FMetaDataEntryView MetaDataEntryView = Arguments.FindForColumn(ColumnTypeInfo, IsEditableName);

			if (MetaDataEntryView.IsSet())
			{
				if (const bool* EditableMetaDataPtr = MetaDataEntryView.TryGetExact<bool>())
				{
					bEditable = *EditableMetaDataPtr;
				}
			}

			if (bEditable)
			{
				// If the column struct only contains a single property, and that property type can be rendered nicely into single cell, we do that.
				// This piggybacks off the FPropertyEditorModule that's used in other areas of the editor to create the property edit widgets.
				// This means it respects property flags like EditAnywhere and meta=(EditConditions=false) to allow editing / make the data read only.
				bool bHasSingleProperty = false;
				TFieldIterator<FProperty> PropIt(ColumnTypeInfo.Get());
				FProperty* OnlyProperty = PropIt ? *PropIt : nullptr;
				if (OnlyProperty)
				{
					++PropIt;
					bHasSingleProperty = OnlyProperty && !PropIt;
				}

				if (bHasSingleProperty)
				{
					// Certain built-in struct types can be rendered nicely in a single cell.
					auto IsSupportedStruct = [](FProperty* StructProperty)
						{
							static TSet<FName> SupportedStructs =
							{
								NAME_Rotator, NAME_Color, NAME_LinearColor, NAME_Vector, NAME_Quat, NAME_Vector4, NAME_Vector2D, NAME_IntPoint
							};

							FStructProperty* CastedStructProperty = CastFieldChecked<FStructProperty>(StructProperty);

							return CastedStructProperty->Struct && SupportedStructs.Contains(CastedStructProperty->Struct->GetFName());
						};

					const bool bIsUnsupported = OnlyProperty->IsA<FArrayProperty>()
						|| OnlyProperty->IsA<FMapProperty>()
						|| (OnlyProperty->IsA<FStructProperty>() && !IsSupportedStruct(OnlyProperty));

					if (!bIsUnsupported)
					{
						TSharedRef<FTedsColumnStructProvider> Provider = MakeShared<FTedsColumnStructProvider>(DataStorage, TargetRow, ColumnTypeInfo);

						FSinglePropertyParams Params;
						Params.NamePlacement = EPropertyNamePlacement::Hidden;
						Params.bHideAssetThumbnail = true;

						FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

						if (TSharedPtr<ISinglePropertyView> PropertyView = PropertyEditor.CreateSingleProperty(Provider, OnlyProperty->GetFName(), Params))
						{
							// Notify TEDS that the column memory has been mutated so any registered SyncDataStorageToExternal processors push the change back out.
							PropertyView->SetOnPropertyValueChanged(FSimpleDelegate::CreateLambda([DataStorage, TargetRow]()
								{
									if (DataStorage && DataStorage->IsRowAssigned(TargetRow))
									{
										DataStorage->AddColumn<FTypedElementSyncBackToWorldTag>(TargetRow);
									}
								}));

							return PropertyView.ToSharedRef();
						}
					}
				}
			}
		}
	}

	// Fall back to just showing the exported text if we can't edit this cell for whatever reason. 
	return Super::CreateWidget(DataStorage, DataStorageUi, TargetRow, WidgetRow, Arguments);
}
