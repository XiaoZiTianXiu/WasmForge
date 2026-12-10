// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StructOutputDataCustomization.h"

#include "AnimNode_ChooserPlayer.h"
#include "Chooser.h"
#include "ChooserColumnHeader.h"
#include "ChooserPropertyAccess.h"
#include "PropertyHandle.h"
#include "DetailWidgetRow.h"
#include "GraphEditorSettings.h"
#include "IChooserParameterStruct.h"
#include "SClassViewer.h"
#include "IDetailChildrenBuilder.h"
#include "IPropertyAccessEditor.h"
#include "ScopedTransaction.h"
#include "InstancedStructDetails.h"
#include "ProxyTable.h"
#include "ProxyTableEditor.h"
#include "IPropertyUtilities.h"

#define LOCTEXT_NAMESPACE "StructOutputCustomization"

namespace UE::ProxyTableEditor
{

namespace
{
	// The proxy asset a struct output writes through is what supplies the context, and the user can
	// swap it while this widget is alive, so this is resolved on demand rather than at construction.
	IHasContextClass* ResolveContextOwner(TSharedRef<IPropertyHandle> PropertyHandle)
	{
		// Preferred path: the row-selection details panel binds UProxyRowDetails wrappers
		// (see FProxyTableEditor::RefreshRowSelectionDetails). The FProxyStructOutput entries
		// are surfaced through a flat FInstancedPropertyBag, so the parent-chain walk below
		// can't recover the owning FProxyEntry. Read it from the wrapper directly.
		TArray<UObject*> OuterObjects;
		PropertyHandle->GetOuterObjects(OuterObjects);
		for (UObject* Outer : OuterObjects)
		{
			const UProxyRowDetails* RowDetails = Cast<UProxyRowDetails>(Outer);
			if (RowDetails && RowDetails->ProxyTable && RowDetails->ProxyTable->Entries.IsValidIndex(RowDetails->Row))
			{
				if (UProxyAsset* ProxyAsset = RowDetails->ProxyTable->Entries[RowDetails->Row].Proxy)
				{
					return static_cast<IHasContextClass*>(ProxyAsset->GetInterfaceAddress(UHasContextClass::StaticClass()));
				}
			}
		}

		// Fallback: customization rendered inside a real FProxyEntry array (e.g. when a UProxyTable
		// is shown directly in a details panel rather than through UProxyRowDetails).
		static const FName ProxyPropertyName = "Proxy";
		if (TSharedPtr<IPropertyHandle> ArrayHandle = PropertyHandle->GetParentHandle())
		{
			if (TSharedPtr<IPropertyHandle> ProxyEntryHandle = ArrayHandle->GetParentHandle())
			{
				if (TSharedPtr<IPropertyHandle> ProxyHandle = ProxyEntryHandle->GetChildHandle(ProxyPropertyName))
				{
					if (CastField<FObjectProperty>(ProxyHandle->GetProperty()))
					{
						void* ValuePtr = nullptr;
						if (ProxyHandle->GetValueData(ValuePtr) == FPropertyAccess::Success && ValuePtr != nullptr)
						{
							const TObjectPtr<UProxyAsset>& ProxyAssetReference = *reinterpret_cast<TObjectPtr<UProxyAsset>*>(ValuePtr);
							if (ProxyAssetReference)
							{
								return static_cast<IHasContextClass*>(ProxyAssetReference->GetInterfaceAddress(UHasContextClass::StaticClass()));
							}
						}
					}
				}
			}
		}

		return nullptr;
	}

	// Resolves the address a handle currently points at, or null if it has no single value
	// (multiple rows selected) or its node has gone stale.
	template <typename T>
	T* GetValuePtr(const TSharedPtr<IPropertyHandle>& Handle)
	{
		void* ValuePtr = nullptr;
		if (Handle.IsValid() && Handle->GetValueData(ValuePtr) == FPropertyAccess::Success)
		{
			return reinterpret_cast<T*>(ValuePtr);
		}
		return nullptr;
	}

	// Temporary data conversion codepath: old struct outputs stored their value as a
	// ProxyPropPoseParams, which FChooserPlayerSettings replaced. Rebuild the equivalent settings
	// rather than throwing the authored data away. Returns true if it took the value over.
	bool ConvertPoseParamsValue(FInstancedStruct& ValueStruct, const UScriptStruct* NewStructType)
	{
		if (NewStructType != FChooserPlayerSettings::StaticStruct()
			|| !ValueStruct.IsValid()
			|| ValueStruct.GetScriptStruct()->GetName() != "ProxyPropPoseParams")
		{
			return false;
		}

		const UScriptStruct* Struct = ValueStruct.GetScriptStruct();
		const void* StructData = ValueStruct.GetMemory();

		FDoubleProperty* FrameProperty = CastField<FDoubleProperty>(Struct->CustomFindProperty("Frame"));
		double Frame = 0.0;
		FrameProperty->GetValue_InContainer(StructData, &Frame);

		FBoolProperty* IsMirroredProperty = CastField<FBoolProperty>(Struct->CustomFindProperty("IsMirrored"));
		bool bIsMirrored = false;
		IsMirroredProperty->GetValue_InContainer(StructData, &bIsMirrored);

		FMapProperty* CurvesProperty = CastField<FMapProperty>(Struct->CustomFindProperty("Curves"));
		// copy Map
		TMap<FName, double> Map = *reinterpret_cast<const TMap<FName, double>*>(static_cast<const uint8*>(StructData) + CurvesProperty->GetOffset_ForInternal());

		ValueStruct.InitializeAs(NewStructType);

		FChooserPlayerSettings* ChooserPlayerSettings = reinterpret_cast<FChooserPlayerSettings*>(ValueStruct.GetMutableMemory());

		ChooserPlayerSettings->PlaybackRate = 0.0;
		ChooserPlayerSettings->StartTime = Frame / 30.0;
		ChooserPlayerSettings->bMirror = bIsMirrored;

		for (auto& pair : Map)
		{
			ChooserPlayerSettings->CurveOverrides.Values.Add(FAnimCurveOverride{pair.Key, (float)pair.Value});
		}

		return true;
	}
}

void FStructOutputDataCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	TSharedPtr<IPropertyUtilities> PropUtils = CustomizationUtils.GetPropertyUtilities();

	static const FName OutputBindingName = "OutputBinding";
	TSharedPtr<IPropertyHandle> OutputBindingHandle = PropertyHandle->GetChildHandle(OutputBindingName);

	static const FName ValueName = "Value";
	TSharedPtr<IPropertyHandle> ValueHandle = PropertyHandle->GetChildHandle(ValueName);

	TArray<UObject*> OuterObjects;
	PropertyHandle->GetOuterObjects(OuterObjects);

	// Same binding widget the Lookup Proxy result uses for its Proxy Table parameter: it offers
	// every registered FChooserParameterStructBase implementation, so blueprint property access and
	// UAF variables both show up here without this customization knowing about either.
	::UE::ChooserEditor::FParameterBindingWidgetArgs BindingArgs;
	BindingArgs.TransactionObject = OuterObjects.IsEmpty() ? nullptr : OuterObjects[0];
	BindingArgs.ParameterBaseType = FChooserParameterStructBase::StaticStruct();
	BindingArgs.GetParameter = [OutputBindingHandle]() { return GetValuePtr<FInstancedStruct>(OutputBindingHandle); };
	BindingArgs.GetContextOwner = [PropertyHandle]() -> const IHasContextClass* { return ResolveContextOwner(PropertyHandle); };
	BindingArgs.Access = ::UE::ChooserEditor::EChooserParameterAccess::Write;

	// The menu has already written the new binding by the time this runs. Re-type the value to match
	// what it now writes to, then push the change through the handle so that the proxy table editor
	// copies the row back out of its property bag (FProxyTableEditor::NotifyPostChange).
	BindingArgs.BindingChanged = [PropertyHandle, OutputBindingHandle, ValueHandle, PropUtils]()
	{
		FInstancedStruct* OutputBinding = GetValuePtr<FInstancedStruct>(OutputBindingHandle);
		FInstancedStruct* ValueStruct = GetValuePtr<FInstancedStruct>(ValueHandle);
		if (OutputBinding == nullptr || ValueStruct == nullptr)
		{
			return;
		}

		const FChooserParameterStructBase* OutputParameter = OutputBinding->GetPtr<FChooserParameterStructBase>();
		const UScriptStruct* StructType = OutputParameter ? OutputParameter->GetStructType() : nullptr;

		bool bValueTypeChanged = false;
		if (!ConvertPoseParamsValue(*ValueStruct, StructType) && ValueStruct->GetScriptStruct() != StructType)
		{
			ValueStruct->InitializeAs(StructType);
			bValueTypeChanged = true;
		}

		PropertyHandle->NotifyPostChange(EPropertyChangeType::ValueSet);

		// The value's child rows are built from its struct type, so they have to be rebuilt.
		if (bValueTypeChanged && PropUtils.IsValid())
		{
			PropUtils->ForceRefresh();
		}
	};

	HeaderRow
	.NameContent()
	[
		PropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	[
		::UE::ChooserEditor::MakeParameterBindingWidget(BindingArgs)
	];
}

void FStructOutputDataCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	static FName ValueName = "Value";

	uint32 NumChildren = 0;
	StructPropertyHandle->GetNumChildren(NumChildren);

	for (uint32 ChildIndex = 0; ChildIndex < NumChildren; ++ChildIndex)
	{
		TSharedPtr<IPropertyHandle> CurrentProperty = StructPropertyHandle->GetChildHandle(ChildIndex);
		if (CurrentProperty->GetProperty()->GetFName() == ValueName)
		{
			// show the child properties of "Value" as our child properties
			TSharedRef<FInstancedStructDataDetails> DataDetails = MakeShared<FInstancedStructDataDetails>(CurrentProperty);
			ChildBuilder.AddCustomBuilder(DataDetails);
		}
	}
}

}


#undef LOCTEXT_NAMESPACE
