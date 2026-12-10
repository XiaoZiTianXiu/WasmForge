// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimDetailsValueEnumCustomization.h"

#include "Algo/AnyOf.h"
#include "AnimDetails/AnimDetailsProxyManager.h"
#include "AnimDetails/Proxies/AnimDetailsProxyBase.h"
#include "AnimDetails/Proxies/AnimDetailsProxyEnum.h"
#include "AnimDetails/Widgets/SAnimDetailsPropertySelectionBorder.h"
#include "ControlRig.h"
#include "DetailWidgetRow.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "Rigs/RigHierarchy.h"
#include "ScopedTransaction.h"
#include "SEnumCombo.h"

namespace UE::ControlRigEditor
{
	TSharedRef<IPropertyTypeCustomization> FAnimDetailsValueEnumCustomization::MakeInstance()
	{
		return MakeShared<FAnimDetailsValueEnumCustomization>();
	}

	void FAnimDetailsValueEnumCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InStructPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
	{
		FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		UAnimDetailsProxyManager* ProxyManager = EditMode ? EditMode->GetAnimDetailsProxyManager() : nullptr;

		if (!ProxyManager ||
			IsStructPropertyHiddenByFilter(InStructPropertyHandle))
		{
			InStructPropertyHandle->MarkHiddenByCustomization();
			return;
		}

		EnumIndexPropertyHandle = InStructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FAnimDetailsEnum, EnumIndex));
		if (!ensureMsgf(EnumIndexPropertyHandle.IsValid(), TEXT("Unexpected cannot get enum index property handle for FAnimDetailsEnum")))
		{
			return;
		}

		const UEnum* EnumType = GetEnumType();
		if (!EnumType)
		{
			return;
		}

		// The selection border overlays a transparent hit target over the name, so a tooltip on the
		// inner text never receives the hover. Set the tooltip on the border, which is an ancestor of
		// that overlay, so it shows.
		TArray<UObject*> NameOuterObjects;
		InStructPropertyHandle->GetOuterObjects(NameOuterObjects);
		const FText CombineModeTooltip = UAnimDetailsProxyBase::GetLayeredCombineModeTooltip(NameOuterObjects);

		const TSharedRef<SWidget> NameContentWidget =
			SNew(SAnimDetailsPropertySelectionBorder, *ProxyManager, EnumIndexPropertyHandle.ToSharedRef())
			[
				MakePropertyNameWidget(InStructPropertyHandle)
			];
		if (!CombineModeTooltip.IsEmpty())
		{
			NameContentWidget->SetToolTipText(CombineModeTooltip);
		}

		HeaderRow
			.NameContent()
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Fill)
			[
				NameContentWidget
			]
			.ValueContent()
			.VAlign(VAlign_Center)
			[
				SNew(SOverlay)

				+ SOverlay::Slot()
				[
					SNew(SEnumComboBox, EnumType)
					.EnumValueSubset(GetLimitedEnumValues())
					.OnEnumSelectionChanged(this, &FAnimDetailsValueEnumCustomization::OnEnumValueChanged)
					.CurrentValue(this, &FAnimDetailsValueEnumCustomization::GetEnumIndex)
				]

				+ SOverlay::Slot()
				[
					SNew(SComboButton)
					.Visibility_Lambda([this]()
						{
							int32 EnumIndex = 0;
							if (EnumIndexPropertyHandle.IsValid() &&
								EnumIndexPropertyHandle->IsValidHandle() &&
								EnumIndexPropertyHandle->GetValue(EnumIndex) == FPropertyAccess::Success)
							{
								return EVisibility::Collapsed;
							}

							return EVisibility::HitTestInvisible;
						})
					.ComboButtonStyle(&FAppStyle::Get().GetWidgetStyle<FComboButtonStyle>("ComboButton"))
					.ButtonContent()
					[
						SNew(STextBlock)
						.TextStyle(&FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
						.Text(NSLOCTEXT("FAnimDetailsValueEnumCustomization", "MultipleValuesText", "Multiple Values"))
					]
				]
			]
			.OverrideResetToDefault(
				FResetToDefaultOverride::Create(
					TAttribute<bool>::CreateSP(this, &FAnimDetailsValueEnumCustomization::IsResetToDefaultVisible),
					FSimpleDelegate::CreateSP(this, &FAnimDetailsValueEnumCustomization::OnResetToDefaultClicked)));
	}

	void FAnimDetailsValueEnumCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InStructPropertyHandle, IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
	{}

	TSharedRef<SWidget> FAnimDetailsValueEnumCustomization::MakePropertyNameWidget(const TSharedRef<IPropertyHandle>& InStructPropertyHandle) const
	{
		TArray<UObject*> OuterObjects;
		InStructPropertyHandle->GetOuterObjects(OuterObjects);

		const UAnimDetailsProxyBase* OuterProxy = OuterObjects.IsEmpty() ? nullptr : Cast<UAnimDetailsProxyBase>(OuterObjects[0]);
		if (OuterProxy)
		{
			const FText PropertyDisplayText = [OuterProxy, &InStructPropertyHandle]()
				{
					const UControlRig* ControlRig = OuterProxy->GetControlRig();
					const URigHierarchy* Hierarchy = ControlRig ? ControlRig->GetHierarchy() : nullptr;
					const FRigControlElement* ControlElement = OuterProxy->GetControlElement();
					if (ControlRig && Hierarchy && ControlElement)
					{
						// For control rig controls, show the show the short element name
						constexpr EElementNameDisplayMode NameDisplayMode = EElementNameDisplayMode::ForceShort;
						return Hierarchy->GetDisplayNameForUI(ControlElement, NameDisplayMode);
					}
					else if (const UMovieSceneTrack* Track = OuterProxy->GetSequencerItem().GetMovieSceneTrack())
					{
						// For sequencer bindings, show the track name
						return Track->GetDisplayName();
					}

					return InStructPropertyHandle->GetPropertyDisplayName();
				}();

			return
				SNew(STextBlock)
				.Text(PropertyDisplayText)
				.Font(FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont"));
		}
		else
		{
			return SNullWidget::NullWidget;
		}
	}

	void FAnimDetailsValueEnumCustomization::OnEnumValueChanged(int32 InValue, ESelectInfo::Type InSelectInfo)
	{
		if (EnumIndexPropertyHandle.IsValid() && EnumIndexPropertyHandle->IsValidHandle())
		{
			EnumIndexPropertyHandle->SetValue(InValue);
		}
	}

	bool FAnimDetailsValueEnumCustomization::IsStructPropertyHiddenByFilter(const TSharedRef<class IPropertyHandle>& InStructPropertyHandle) const
	{
		FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		UAnimDetailsProxyManager* ProxyManager = EditMode ? EditMode->GetAnimDetailsProxyManager() : nullptr;

		return
			ProxyManager &&
			!ProxyManager->GetAnimDetailsFilter().ContainsStructProperty(InStructPropertyHandle);
	}

	const UEnum* FAnimDetailsValueEnumCustomization::GetEnumType() const
	{
		if (EnumIndexPropertyHandle.IsValid() && EnumIndexPropertyHandle->IsValidHandle())
		{
			TArray<UObject*> OuterObjects;
			EnumIndexPropertyHandle->GetOuterObjects(OuterObjects);

			UAnimDetailsProxyEnum* EnumProxy = OuterObjects.IsEmpty() ? nullptr : Cast<UAnimDetailsProxyEnum>(OuterObjects[0]);
			return EnumProxy ? EnumProxy->Enum.EnumType : nullptr;
		}

		return nullptr;
	}

	TArray<int32> FAnimDetailsValueEnumCustomization::GetLimitedEnumValues() const
	{
		if (!EnumIndexPropertyHandle.IsValid() ||
			!EnumIndexPropertyHandle->IsValidHandle())
		{
			return {};
		}

		TArray<UObject*> OuterObjects;
		EnumIndexPropertyHandle->GetOuterObjects(OuterObjects);

		const UAnimDetailsProxyBase* Proxy = OuterObjects.IsEmpty() ? nullptr : Cast<UAnimDetailsProxyBase>(OuterObjects[0]);
		const UControlRig* ControlRig = Proxy ? Proxy->GetControlRig() : nullptr;
		const URigHierarchy* Hierarchy = ControlRig ? ControlRig->GetHierarchy() : nullptr;
		const FRigControlElement* ControlElement = Proxy ? Proxy->GetControlElement() : nullptr;
		if (!Hierarchy || !ControlElement)
		{
			return {};
		}

		return Hierarchy->GetControlSettingsTopology(ControlElement).GetLimitedEnumValues();
	}

	int32 FAnimDetailsValueEnumCustomization::GetEnumIndex() const
	{
		int32 EnumIndex = 0;
		if (EnumIndexPropertyHandle.IsValid() &&
			EnumIndexPropertyHandle->IsValidHandle() &&
			EnumIndexPropertyHandle->GetValue(EnumIndex) == FPropertyAccess::Success)
		{
			return EnumIndex;
		}

		return 0;
	}

	bool FAnimDetailsValueEnumCustomization::IsResetToDefaultVisible() const
	{
		if (!EnumIndexPropertyHandle.IsValid() ||
			!EnumIndexPropertyHandle->IsValidHandle())
		{
			return false;
		}

		const FName PropertyName = GET_MEMBER_NAME_CHECKED(FAnimDetailsEnum, EnumIndex);

		TArray<UObject*> OuterObjects;
		EnumIndexPropertyHandle->GetOuterObjects(OuterObjects);

		return Algo::AnyOf(OuterObjects,
			[&PropertyName](const UObject* OuterObject)
			{
				const UAnimDetailsProxyBase* Proxy = Cast<const UAnimDetailsProxyBase>(OuterObject);
				return Proxy && !Proxy->HasDefaultValue(PropertyName);
			});
	}

	void FAnimDetailsValueEnumCustomization::OnResetToDefaultClicked()
	{
		if (!EnumIndexPropertyHandle.IsValid() ||
			!EnumIndexPropertyHandle->IsValidHandle())
		{
			return;
		}

		const FName PropertyName = GET_MEMBER_NAME_CHECKED(FAnimDetailsEnum, EnumIndex);

		TArray<UObject*> OuterObjects;
		EnumIndexPropertyHandle->GetOuterObjects(OuterObjects);

		const FScopedTransaction ResetValueToDefaultTransaction(NSLOCTEXT("FAnimDetailsValueEnumCustomization", "ResetValueToDefaultTransaction", "Reset Value To Default"));

		// Reset all then propagate all values so every proxy is evaluated in the new state
		for (UObject* OuterObject : OuterObjects)
		{
			if (UAnimDetailsProxyBase* Proxy = Cast<UAnimDetailsProxyBase>(OuterObject))
			{
				Proxy->Modify();
				Proxy->ResetPropertyToDefault(PropertyName);
			}
		}

		for (UObject* OuterObject : OuterObjects)
		{
			if (UAnimDetailsProxyBase* Proxy = Cast<UAnimDetailsProxyBase>(OuterObject))
			{
				Proxy->PropagateValues();
			}
		}
	}
}
