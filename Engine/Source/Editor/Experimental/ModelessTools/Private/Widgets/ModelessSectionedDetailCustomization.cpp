// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/ModelessSectionedDetailCustomization.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailPropertyRow.h"
#include "InteractiveTool.h"
#include "PropertyHandle.h"
#include "Tools/PropertyOverrideRegistry.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

namespace UE::ModelessTools
{

namespace
{
	/**
	 * Decompose a composed override key "OwnerClass.PropertyName.Purpose" and
	 * return the PropertyName middle segment. Composition is the inverse of
	 * FPropertyOverrideRegistry::ComposeKey. Returns NAME_None if the key does
	 * not have the expected three-segment shape or is not the Sectioned purpose.
	 */
	FName ExtractSectionedPropertyName(FName Key)
	{
		const FString KeyString = Key.ToString();
		const int32 FirstDot = KeyString.Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromStart);
		if (FirstDot == INDEX_NONE)
		{
			return NAME_None;
		}
		const int32 LastDot = KeyString.Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		if (LastDot == INDEX_NONE || LastDot <= FirstDot + 1)
		{
			return NAME_None;
		}

		const FString PurposeString = KeyString.Mid(LastDot + 1);
		if (FName(*PurposeString) != PurposeNames::Sectioned)
		{
			return NAME_None;
		}

		return FName(*KeyString.Mid(FirstDot + 1, LastDot - FirstDot - 1));
	}
}

void FModelessSectionedDetailCustomization::CustomizeDetails(IDetailLayoutBuilder& Builder)
{
	/**
	 * The IDetailsView is configured with bAllowMultipleTopLevelObjects=true
	 * so each property-set UObject becomes its own top-level entry. The
	 * customization is registered per-class and is invoked once per top-level
	 * object whose class matches; GetObjectsBeingCustomized returns just the
	 * objects of the matching class for this invocation.
	 */
	TArray<TWeakObjectPtr<UObject>> Objects;
	Builder.GetObjectsBeingCustomized(Objects);
	if (Objects.Num() == 0 || !Objects[0].IsValid())
	{
		return;
	}
	UObject* PropertySet = Objects[0].Get();
	UInteractiveTool* OwnerTool = WeakTool.Get();

	for (const TPair<FName, FPropertyOverrideMapColumn::FGenerator>& Pair : OverrideMap.Generators)
	{
		const FName PropertyName = ExtractSectionedPropertyName(Pair.Key);
		if (PropertyName.IsNone())
		{
			continue;
		}

		TSharedRef<IPropertyHandle> Handle = Builder.GetProperty(PropertyName, PropertySet->GetClass());
		if (!Handle->IsValidHandle())
		{
			continue;
		}

		IDetailPropertyRow* Row = Builder.EditDefaultProperty(Handle);
		if (Row == nullptr)
		{
			continue;
		}

		TOptional<FModelessPropertyOverride> Result = Pair.Value(PropertySet, OwnerTool);
		if (!Result.IsSet())
		{
			continue;
		}

		if (Result->bIsWholeRow)
		{
			Row->CustomWidget(/*bShowChildren=*/false)
				.WholeRowContent()
				[
					Result->Widget
				];
		}
		else
		{
			Row->CustomWidget(/*bShowChildren=*/false)
				.NameContent()
				[
					Handle->CreatePropertyNameWidget()
				]
				.ValueContent()
				[
					Result->Widget
				];
		}
	}
}

}
