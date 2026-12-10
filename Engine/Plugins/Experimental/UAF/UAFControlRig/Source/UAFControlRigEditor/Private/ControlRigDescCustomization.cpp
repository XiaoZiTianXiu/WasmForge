// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigDescCustomization.h"

#include "AnimNextControlRigModule.h"
#include "AssetRegistry/AssetData.h"
#include "ControlRigAssetReference.h"
#include "ControlRigBlueprintLegacy.h"
#include "ControlRigRuntimeAsset.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "IPropertyUtilities.h"
#include "Misc/StringOutputDevice.h"
#include "PropertyCustomizationHelpers.h"
#include "ScopedTransaction.h"
#include "UAFControlRigKind.h"
#include "UAF/AnimNodes/UAFControlRigModifierNode.h"
#include "UAF/AnimNodes/UAFControlRigNode.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ControlRigDescCustomization"

namespace UE::UAF::Editor
{
	namespace Private
	{
		static const FName ControlRigReferenceName(TEXT("ControlRigReference"));

		template<typename DescType>
		static void RefreshDescAs(void* StructMemory)
		{
			static_cast<DescType*>(StructMemory)->Refresh();
		}

		template<typename DescType>
		static void ConditionalRefreshDescAs(void* StructMemory)
		{
			static_cast<DescType*>(StructMemory)->ConditionalRefresh();
		}

		static bool IsControlRigDescStruct(const UStruct* Struct)
		{
			return Struct == FUAFControlRigDesc::StaticStruct() || Struct == FUAFControlRigModifierDesc::StaticStruct();
		}

		// The Control Rig descriptor type of the property itself, or null. Set for a descriptor that is a struct member,
		// whose outer struct is the struct that holds it. Null for a descriptor shown as the root of a struct on scope
		static const UScriptStruct* GetPropertyDescStruct(const TSharedPtr<IPropertyHandle>& PropertyHandle)
		{
			const FStructProperty* StructProperty = CastField<FStructProperty>(PropertyHandle->GetProperty());
			return StructProperty != nullptr && IsControlRigDescStruct(StructProperty->Struct) ? StructProperty->Struct.Get() : nullptr;
		}

		// The Control Rig descriptor type that every selected object holds, or null when they hold different types or
		// a type that is not a Control Rig descriptor
		static const UScriptStruct* ResolveControlRigDescStruct(const TSharedRef<IPropertyHandle>& PropertyHandle)
		{
			// The same property in every selected object, so the same type
			if (const UScriptStruct* PropertyStruct = GetPropertyDescStruct(PropertyHandle))
			{
				return PropertyStruct;
			}

			TArray<TSharedPtr<FStructOnScope>> OuterStructs;
			PropertyHandle->GetOuterStructs(OuterStructs);

			const UStruct* CommonStruct = nullptr;
			for (const TSharedPtr<FStructOnScope>& OuterStruct : OuterStructs)
			{
				const UStruct* Struct = OuterStruct.IsValid() ? OuterStruct->GetStruct() : nullptr;
				if (Struct == nullptr || (CommonStruct != nullptr && Struct != CommonStruct))
				{
					return nullptr;
				}

				CommonStruct = Struct;
			}

			return IsControlRigDescStruct(CommonStruct) ? static_cast<const UScriptStruct*>(CommonStruct) : nullptr;
		}

		// The reference that every selected descriptor holds. False when they hold different ones. GetValueData cannot
		// tell, because it reports several selected objects as different values even when they agree
		static bool GetCommonReference(const TSharedRef<IPropertyHandle>& ReferenceHandle, FControlRigAssetStrongReference& OutReference)
		{
			bool bFirst = true;
			bool bUniform = true;
			ReferenceHandle->EnumerateConstRawData([&OutReference, &bFirst, &bUniform](const void* RawData, const int32 DataIndex, const int32 NumDatas)
				{
					static const FControlRigAssetStrongReference EmptyReference;
					const FControlRigAssetStrongReference& Reference = RawData != nullptr ? *static_cast<const FControlRigAssetStrongReference*>(RawData) : EmptyReference;
					if (bFirst)
					{
						OutReference = Reference;
						bFirst = false;
						return true;
					}

					bUniform = Reference == OutReference;
					return bUniform;
				});

			if (!bUniform)
			{
				OutReference = FControlRigAssetStrongReference();
			}
			return bUniform;
		}
	}

	FControlRigDescCustomization::~FControlRigDescCustomization()
	{
		if (OnObjectsReinstancedHandle.IsValid())
		{
			ControlRig::FAnimNextControlRigModule::OnObjectsReinstanced.Remove(OnObjectsReinstancedHandle);
		}
	}

	void FControlRigDescCustomization::SpawnRigRefusedNotification(const FControlRigAssetStrongReference& Reference)
	{
		// A commandlet or an automation run without a UI has no notification area
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}

		const FText RigName = FText::FromString(Reference.GetName());
		FNotificationInfo Info(Reference.IsRigModule()
			? FText::Format(LOCTEXT("RigModuleRefused", "Cannot use '{0}' here, because it is a rig module. A rig module runs only inside a modular rig."), RigName)
			: FText::Format(LOCTEXT("RigRefused", "Cannot use '{0}' on this node, because its kind does not suit it. A rig that modifies the pose reaching it (for example, one with a Backwards Solve event) needs a Control Rig Modifier node, and any other rig needs a Control Rig node. To change the node, pick the rig in the asset selector of the node. If the rig changed, save it so that the asset pickers see its current kind."), RigName));
		Info.ExpireDuration = 8.0f;
		FSlateNotificationManager::Get().AddNotification(Info);
	}

	void FControlRigDescCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
	{
		StructPropertyHandle = InPropertyHandle;

		// Before any early return below, so the header keeps its name whatever this customization can handle
		InHeaderRow
			.NameContent()
		[
			StructPropertyHandle->CreatePropertyNameWidget()
		];

		// Resolved before the check for several selected objects below, so the rig picker filters by kind for any
		// selection that holds a single descriptor type
		ControlRigDescStruct = Private::ResolveControlRigDescStruct(InPropertyHandle);

		if (TSharedPtr<IPropertyUtilities> PropertyUtils = InCustomizationUtils.GetPropertyUtilities())
		{
			const TArray<TWeakObjectPtr<UObject>>& SelectedObjects = PropertyUtils->GetSelectedObjects();
			if (SelectedObjects.Num() != 1)
			{
				// We don't handle multi-node selection
				return;
			}
		}

		ScopedControlRigDesc = GetControlRigDesc(InPropertyHandle);

		if (!ScopedControlRigDesc.IsValid() || ScopedControlRigDesc->GetStructMemory() == nullptr)
		{
			return;
		}

		// Resolve the calls from the struct type. The two descriptors share no base, so the right
		// offsets come from the type rather than from a cast
		const UStruct* DescStruct = ScopedControlRigDesc->GetStruct();
		if (DescStruct == FUAFControlRigDesc::StaticStruct())
		{
			RefreshFn = &Private::RefreshDescAs<FUAFControlRigDesc>;
			ConditionalRefreshFn = &Private::ConditionalRefreshDescAs<FUAFControlRigDesc>;
		}
		else if (DescStruct == FUAFControlRigModifierDesc::StaticStruct())
		{
			RefreshFn = &Private::RefreshDescAs<FUAFControlRigModifierDesc>;
			ConditionalRefreshFn = &Private::ConditionalRefreshDescAs<FUAFControlRigModifierDesc>;
		}
		else
		{
			// GetControlRigDesc finds a descriptor shown as a root or as a member, so this is a new descriptor type that
			// was registered for this customization without being handled here. Its memory must not be refreshed
			ensureMsgf(false, TEXT("FControlRigDescCustomization does not handle '%s'."), DescStruct != nullptr ? *DescStruct->GetName() : TEXT("null"));
			return;
		}

		// If this desc loaded before its ControlRig asset, its cached data is still stale.
		ConditionalRefreshFn(ScopedControlRigDesc->GetStructMemory());

		OnObjectsReinstancedHandle = ControlRig::FAnimNextControlRigModule::OnObjectsReinstanced.AddRaw(this, &FControlRigDescCustomization::OnObjectsReinstanced);

		// The picker row writes the reference through ApplyReference, which refreshes. Only the default row needs this
		TSharedPtr<IPropertyHandle> ControlRigRefHandle = InPropertyHandle->GetChildHandle(Private::ControlRigReferenceName);
		if (ControlRigDescStruct == nullptr && ControlRigRefHandle.IsValid())
		{
			ControlRigRefHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateLambda([this]()
				{
					RefreshDesc();
				}));
		}

		if (TSharedPtr<IPropertyHandle> ControlRigSkeletonHandle = InPropertyHandle->GetChildHandle(FName("Skeleton")))
		{
			ControlRigSkeletonHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateLambda([this]()
				{
					RefreshDesc();
				}));
		}

		if (TSharedPtr<IPropertyHandle> InputBindingsHandle = InPropertyHandle->GetChildHandle(FName("InputBindings")))
		{
			InputBindingsHandle->SetOnChildPropertyValueChanged(FSimpleDelegate::CreateLambda([this]()
				{
					RefreshDesc();
				}));
		}
	}

	void FControlRigDescCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils)
	{
		// --- Add struct default members, as they would be without the customization ---
		uint32 NumChildren = 0;
		if (InPropertyHandle->GetNumChildren(NumChildren) == FPropertyAccess::Success)
		{
			for (uint32 Index = 0; Index < NumChildren; ++Index)
			{
				TSharedRef<IPropertyHandle> ChildPropertyHandle = InPropertyHandle->GetChildHandle(Index).ToSharedRef();

				const FProperty* ChildProperty = ChildPropertyHandle->GetProperty();
				if (ControlRigDescStruct != nullptr && ChildProperty != nullptr && ChildProperty->GetFName() == Private::ControlRigReferenceName)
				{
					AddControlRigPickerRow(InChildBuilder, ChildPropertyHandle);
					continue;
				}

				InChildBuilder.AddProperty(ChildPropertyHandle);
			}
		}
	}

	TSharedPtr<FStructOnScope> FControlRigDescCustomization::GetControlRigDesc(const TSharedPtr<IPropertyHandle>& StructPropertyHandle)
	{
		TArray<TSharedPtr<FStructOnScope>> OutStructs;
		StructPropertyHandle->GetOuterStructs(OutStructs);

		const TSharedPtr<FStructOnScope> OuterStruct = OutStructs.Num() == 1 ? OutStructs[0] : nullptr;
		if (OuterStruct.IsValid() && Private::IsControlRigDescStruct(OuterStruct->GetStruct()))
		{
			return OuterStruct;
		}

		// A descriptor that is a member of another struct. The outer struct is that other struct, so point at the
		// member instead. The details view owns the memory and rebuilds this customization when it goes away
		if (const UScriptStruct* PropertyStruct = Private::GetPropertyDescStruct(StructPropertyHandle))
		{
			void* DescData = nullptr;
			if (StructPropertyHandle->GetValueData(DescData) == FPropertyAccess::Success && DescData != nullptr)
			{
				return MakeShared<FStructOnScope>(PropertyStruct, static_cast<uint8*>(DescData));
			}
		}

		// Any other outer struct reaches the check in CustomizeHeader, which reports a type that it does not handle
		return OuterStruct;
	}

	void FControlRigDescCustomization::OnObjectsReinstanced(const TMap<UObject*, UObject*>& OldToNewInstanceMap)
	{
		for (const TPair<UObject*, UObject*>& Pair : OldToNewInstanceMap)
		{
			UObject* NewObject = Pair.Value;
			if ((NewObject != nullptr) && NewObject->IsA<UControlRig>())
			{
				RefreshDesc();
				break;
			}
		}
	}

	void FControlRigDescCustomization::AddControlRigPickerRow(IDetailChildrenBuilder& ChildBuilder, const TSharedRef<IPropertyHandle>& ReferenceHandle)
	{
		// The details view can rebuild while a menu is open, and destroys this customization when it does
		const TWeakPtr<FControlRigDescCustomization> WeakThis = StaticCastSharedRef<FControlRigDescCustomization>(AsShared());

		ChildBuilder.AddProperty(ReferenceHandle).CustomWidget()
			// The default paste writes the reference without the kind check that the picker applies
			.PasteAction(FUIAction(FExecuteAction::CreateLambda([WeakThis, ReferenceHandle]()
				{
					if (const TSharedPtr<FControlRigDescCustomization> This = WeakThis.Pin())
					{
						This->PasteControlRig(ReferenceHandle);
					}
				})))
			// The default reset writes the reference without a refresh, so each descriptor would keep the bindings of
			// the old rig. The default value is an empty reference
			.OverrideResetToDefault(FResetToDefaultOverride::Create(
				FIsResetToDefaultVisible::CreateLambda([ReferenceHandle](TSharedPtr<IPropertyHandle>)
					{
						FControlRigAssetStrongReference Reference;
						return !Private::GetCommonReference(ReferenceHandle, Reference) || Reference.IsValid();
					}),
				FResetToDefaultHandler::CreateLambda([WeakThis, ReferenceHandle](TSharedPtr<IPropertyHandle>)
					{
						if (const TSharedPtr<FControlRigDescCustomization> This = WeakThis.Pin())
						{
							This->ApplyReference(ReferenceHandle, FControlRigAssetStrongReference(), LOCTEXT("ResetRigTransaction", "Reset Control Rig"));
						}
					})))
			.NameContent()
			[
				ReferenceHandle->CreatePropertyNameWidget()
			]
			.ValueContent()
			.MinDesiredWidth(250.0f)
			[
				SAssignNew(ControlRigComboButton, SComboButton)
					.OnGetMenuContent_Lambda([WeakThis, ReferenceHandle]()
						{
							if (const TSharedPtr<FControlRigDescCustomization> This = WeakThis.Pin())
							{
								return This->MakeControlRigPickerMenu(ReferenceHandle);
							}
							return SNullWidget::NullWidget;
						})
					.ButtonContent()
					[
						SNew(STextBlock)
							.Font(IDetailLayoutBuilder::GetDetailFont())
							.Text_Lambda([ReferenceHandle]()
								{
									FControlRigAssetStrongReference Reference;
									if (!Private::GetCommonReference(ReferenceHandle, Reference))
									{
										return LOCTEXT("MultipleRigs", "Multiple Values");
									}

									if (!Reference.IsValid())
									{
										return LOCTEXT("NoRig", "None");
									}

									return FText::FromString(Reference.GetName());
								})
					]
			];
	}

	TSharedRef<SWidget> FControlRigDescCustomization::MakeControlRigPickerMenu(const TSharedRef<IPropertyHandle>& ReferenceHandle)
	{
		FAssetData CurrentAsset;
		FControlRigAssetStrongReference CurrentReference;
		if (Private::GetCommonReference(ReferenceHandle, CurrentReference))
		{
			if (UObject* EditorAsset = CurrentReference.GetEditorAsset())
			{
				CurrentAsset = FAssetData(EditorAsset);
			}
		}

		const TArray<const UClass*> AllowedClasses = { UControlRigBlueprint::StaticClass(), UControlRigRuntimeAsset::StaticClass() };

		// This row changes the rig and keeps the descriptor, so it offers only rigs of the kind that the descriptor
		// runs. The node asset selector offers either kind, and replaces the node only while the kind is enforced
		const UScriptStruct* DescStruct = ControlRigDescStruct;
		const FOnShouldFilterAsset ShouldFilterAsset = FOnShouldFilterAsset::CreateLambda([DescStruct](const FAssetData& AssetData)
			{
				return ControlRig::IsRigModule(AssetData) || !ControlRig::DoesRigSuitDesc(ControlRig::GetControlRigKind(AssetData), DescStruct);
			});

		const TWeakPtr<FControlRigDescCustomization> WeakThis = StaticCastSharedRef<FControlRigDescCustomization>(AsShared());

		return PropertyCustomizationHelpers::MakeAssetPickerWithMenu(
			CurrentAsset,
			/*AllowClear*/ true,
			AllowedClasses,
			TArray<UFactory*>(),
			ShouldFilterAsset,
			FOnAssetSelected::CreateLambda([WeakThis, ReferenceHandle](const FAssetData& AssetData)
				{
					if (const TSharedPtr<FControlRigDescCustomization> This = WeakThis.Pin())
					{
						This->SetControlRigFromAsset(ReferenceHandle, AssetData);
					}
				}),
			FSimpleDelegate::CreateLambda([WeakThis]()
				{
					const TSharedPtr<FControlRigDescCustomization> This = WeakThis.Pin();
					if (This.IsValid() && This->ControlRigComboButton.IsValid())
					{
						This->ControlRigComboButton->SetIsOpen(false);
					}
				}),
			// Gives the picker the assets that own the property, so it applies the same reference rules as the
			// default row, such as the rules between game feature plugins
			ReferenceHandle);
	}

	void FControlRigDescCustomization::SetControlRigFromAsset(const TSharedRef<IPropertyHandle>& ReferenceHandle, const FAssetData& AssetData)
	{
		// An invalid asset is the Clear entry, which leaves an empty reference
		FControlRigAssetStrongReference NewReference;
		if (AssetData.IsValid())
		{
			// A rig that fails to load changes nothing, where an empty reference would clear the rig
			UObject* Asset = AssetData.GetAsset();
			if (Asset == nullptr)
			{
				return;
			}

			if (const UControlRigBlueprint* Blueprint = Cast<UControlRigBlueprint>(Asset))
			{
				NewReference = Blueprint->GetControlRigAssetReference();
			}
			else if (UControlRigRuntimeAsset* RuntimeAsset = Cast<UControlRigRuntimeAsset>(Asset))
			{
				NewReference = RuntimeAsset->GetControlRigAssetReference();
			}
		}

		ApplyReference(ReferenceHandle, NewReference, LOCTEXT("SetRigTransaction", "Set Control Rig"));
	}

	void FControlRigDescCustomization::PasteControlRig(const TSharedRef<IPropertyHandle>& ReferenceHandle)
	{
		FString ClipboardText;
		FPlatformApplicationMisc::ClipboardPaste(ClipboardText);

		// Text that is not a rig reference pastes nothing. The errors go to a local device, because a paste of the
		// wrong clipboard is not worth a log line
		FStringOutputDevice ImportErrors;
		FControlRigAssetStrongReference PastedReference;
		const UScriptStruct* ReferenceStruct = FControlRigAssetStrongReference::StaticStruct();
		if (ReferenceStruct->ImportText(*ClipboardText, &PastedReference, nullptr, PPF_None, &ImportErrors, ReferenceStruct->GetName()) == nullptr)
		{
			return;
		}

		ApplyReference(ReferenceHandle, PastedReference, LOCTEXT("PasteRigTransaction", "Paste Control Rig"));
	}

	void FControlRigDescCustomization::ApplyReference(const TSharedRef<IPropertyHandle>& ReferenceHandle, const FControlRigAssetStrongReference& Reference, const FText& TransactionText)
	{
		// Close the menu before the edit. The edit can rebuild the details view, which destroys this customization,
		// so nothing below the notifications may touch a member
		if (ControlRigComboButton.IsValid())
		{
			ControlRigComboButton->SetIsOpen(false);
		}

		const UScriptStruct* DescStruct = ControlRigDescStruct;
		if (DescStruct == nullptr)
		{
			return;
		}

		if (Reference.IsValid() && (Reference.IsRigModule() || !ControlRig::DoesRigSuitDesc(ControlRig::GetControlRigKind(Reference), DescStruct)))
		{
			SpawnRigRefusedNotification(Reference);
			return;
		}

		// The handle data points at the member inside each descriptor, so the member offset leads back to the
		// descriptor. That reaches every selected descriptor, where the refresh delegate reaches a single one
		const FProperty* ReferenceProperty = DescStruct->FindPropertyByName(Private::ControlRigReferenceName);
		if (!ensure(ReferenceProperty != nullptr))
		{
			return;
		}

		const int32 ReferenceOffset = ReferenceProperty->GetOffset_ForInternal();
		void (*RefreshAs)(void* StructMemory) = DescStruct == FUAFControlRigDesc::StaticStruct()
			? &Private::RefreshDescAs<FUAFControlRigDesc>
			: &Private::RefreshDescAs<FUAFControlRigModifierDesc>;

		const FScopedTransaction Transaction(TransactionText);
		ReferenceHandle->NotifyPreChange();
		ReferenceHandle->EnumerateRawData([&Reference, ReferenceOffset, RefreshAs](void* RawData, const int32 DataIndex, const int32 NumDatas)
			{
				if (RawData != nullptr)
				{
					*static_cast<FControlRigAssetStrongReference*>(RawData) = Reference;
					RefreshAs(static_cast<uint8*>(RawData) - ReferenceOffset);
				}
				return true;
			});
		ReferenceHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
		ReferenceHandle->NotifyFinishedChangingProperties();
	}

	void FControlRigDescCustomization::RefreshDesc()
	{
		if (RefreshFn != nullptr && ScopedControlRigDesc.IsValid())
		{
			if (uint8* StructMemory = ScopedControlRigDesc->GetStructMemory())
			{
				RefreshFn(StructMemory);
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
