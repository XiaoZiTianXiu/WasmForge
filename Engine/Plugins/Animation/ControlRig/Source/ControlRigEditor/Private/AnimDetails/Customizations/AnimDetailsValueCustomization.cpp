// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimDetailsValueCustomization.h"

#include "Algo/AnyOf.h"
#include "AnimDetails/AnimDetailsProxyManager.h"
#include "AnimDetails/AnimDetailsSettings.h"
#include "AnimDetails/Customizations/AnimDetailsSetInstancedPropertyMetadata.h"
#include "AnimDetails/Proxies/AnimDetailsProxyBase.h"
#include "AnimDetails/Proxies/AnimDetailsProxyLocation.h"
#include "AnimDetails/Proxies/AnimDetailsProxyRotation.h"
#include "AnimDetails/Proxies/AnimDetailsProxyScale.h"
#include "AnimDetails/Proxies/AnimDetailsProxyVector2D.h"
#include "AnimDetails/Widgets/SAnimDetailsPropertySelectionBorder.h"
#include "AnimDetails/Widgets/SAnimDetailsValueBoolean.h"
#include "AnimDetails/Widgets/SAnimDetailsValueNumeric.h"
#include "ControlRig.h"
#include "DetailWidgetRow.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "EulerTransform.h"
#include "Fonts/SlateFontInfo.h"
#include "IDetailChildrenBuilder.h"
#include "ISequencer.h"
#include "MovieSceneSequence.h"
#include "PropertyEditorClipboard.h"
#include "Rigs/RigHierarchy.h"
#include "ScopedTransaction.h"
#include "Sequencer/ControlRigSequencerHelpers.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AnimDetailsValueCustomization"

namespace UE::ControlRigEditor
{
	namespace Private
	{
		FAnimDetailsChildWidgetVisiblityHandler::FAnimDetailsChildWidgetVisiblityHandler(const TSharedRef<IPropertyHandle>& InStructPropertyHandle, const TArray<TWeakPtr<SWidget>>& InWeakWidgets)
			: WeakStructPropertyHandle(InStructPropertyHandle)
			, WeakWidgets(InWeakWidgets)
		{
			if (WeakWidgets.IsEmpty())
			{
				return;
			}

			TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[this](float DeltaTime)
				{
					check(!WeakWidgets.IsEmpty());

					const TSharedPtr<SWidget> FirstWidget = WeakWidgets[0].Pin();
					if (!FirstWidget.IsValid())
					{
						return false;
					}

					if (!WeakStructPropertyHandle.IsValid())
					{
						return false;
					}

					const EVisibility Visibility = WeakStructPropertyHandle.Pin()->IsExpanded() ?
						EVisibility::Visible :
						EVisibility::Collapsed;

					if (FirstWidget->GetVisibility() != Visibility)
					{
						for (const TWeakPtr<SWidget>& WeaWidget : WeakWidgets)
						{
							if (WeaWidget.IsValid())
							{
								WeaWidget.Pin()->SetVisibility(Visibility);
							}
						}
					}

					return true;
				}
			));
		}

		FAnimDetailsChildWidgetVisiblityHandler::~FAnimDetailsChildWidgetVisiblityHandler()
		{
			if (TickerHandle.IsValid())
			{
				FTSTicker::RemoveTicker(TickerHandle);
			}
		}
	}

	TSharedRef<IPropertyTypeCustomization> FAnimDetailsValueCustomization::MakeInstance()
	{
		return MakeShared<FAnimDetailsValueCustomization>();
	}

	void FAnimDetailsValueCustomization::CustomizeChildren(
		TSharedRef<IPropertyHandle> InStructPropertyHandle, 
		IDetailChildrenBuilder& InStructBuilder, 
		IPropertyTypeCustomizationUtils& InStructCustomizationUtils)
	{
		FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		UAnimDetailsProxyManager* ProxyManager = EditMode ? EditMode->GetAnimDetailsProxyManager() : nullptr;

		if (!ProxyManager ||
			IsStructPropertyHiddenByFilter(InStructPropertyHandle))
		{
			InStructPropertyHandle->MarkHiddenByCustomization();
			return;
		}

		IDetailCategoryBuilder& CategoryBuilder = InStructBuilder.GetParentCategory();
		DetailBuilder = &CategoryBuilder.GetParentLayout();

		StructPropertyHandle = InStructPropertyHandle;

		const bool bHasMultipleChildHandles = SortedChildHandles.Num() > 1;

		// Details view deferred actions execute before RestoreAllExpandedItems(), so use a one-shot
		// next-frame callback to collapse after the saved expansion state has been restored.
		if (bHasMultipleChildHandles
			&& !GetDefault<UAnimDetailsSettings>()->bExpandTransformProperties
			&& ShouldUseTransformPropertyExpansion(InStructPropertyHandle))
		{
			const TWeakPtr<IPropertyHandle> WeakStructPropertyHandle = InStructPropertyHandle;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[WeakStructPropertyHandle](const float InDeltaTime)
				{
					const TSharedPtr<IPropertyHandle> StructPropertyHandle = WeakStructPropertyHandle.Pin();
					if (StructPropertyHandle.IsValid()
						&& StructPropertyHandle->IsValidHandle()
						&& StructPropertyHandle->IsExpanded())
					{
						StructPropertyHandle->SetExpanded(false);
					}
					return false;
				}));
		}

		// Show custom children if expanded, allowing to select individual controls in the property name row
		TArray<TWeakPtr<SWidget>> ChildContentWidgets;
		for (int32 ChildIndex = 0; ChildIndex < SortedChildHandles.Num(); ++ChildIndex)
		{
			TSharedRef<IPropertyHandle> ChildHandle = SortedChildHandles[ChildIndex];

			if (IsChildPropertyHiddenByFilter(ChildHandle))
			{
				continue;
			}

			TArray<UObject*> OuterObjects;
			ChildHandle->GetOuterObjects(OuterObjects);

			UAnimDetailsProxyBase* FirstProxy = OuterObjects.IsEmpty() ? nullptr : Cast<UAnimDetailsProxyBase>(OuterObjects[0]);
			if (!FirstProxy)
			{
				continue;
			}

			AnimDetailsMetaDataUtil::SetInstancedPropertyMetaData(*FirstProxy, ChildHandle);

			// Show how a layered rig applies this control, so the exposed value is not a mystery.
			const FText CombineModeTooltip = UAnimDetailsProxyBase::GetLayeredCombineModeTooltip(OuterObjects);

			const FText PropertyDisplayText = [bHasMultipleChildHandles, FirstProxy, &ChildHandle, this]()
				{
					// Draw the proxy display name if the property has only one child.
					if (!bHasMultipleChildHandles)
					{
						if (FirstProxy)
						{
							const UControlRig* ControlRig = FirstProxy->GetControlRig();
							const URigHierarchy* Hierarchy = ControlRig ? ControlRig->GetHierarchy() : nullptr;
							const FRigControlElement* ControlElement = FirstProxy->GetControlElement();
							if (ControlRig && Hierarchy && ControlElement)
							{
								// For single control rig controls, show the show the short element name
								constexpr EElementNameDisplayMode NameDisplayMode = EElementNameDisplayMode::ForceShort;
								return Hierarchy->GetDisplayNameForUI(ControlElement, NameDisplayMode);
							}
							else if (const UMovieSceneTrack* Track = FirstProxy->GetSequencerItem().GetMovieSceneTrack())
							{
								// For single sequencer bindings, show the track name
								return Track->GetDisplayName();
							}
						}
					}
					
					return ChildHandle->GetPropertyDisplayName();
				}();

			// Handle visibilty for child content widgets. This is required so that  
			// FAnimDetailsNavigableWidgetRegistry can find the right widget to navigate to.
			const TSharedRef<SWidget> ValueWidget = MakeChildWidget(InStructPropertyHandle, ChildHandle);
			if (bHasMultipleChildHandles)
			{
				ChildContentWidgets.Add(ValueWidget);
			}

			// The selection border overlays a transparent hit target over the name, so a tooltip on the
			// inner text never receives the hover. Set the tooltip on the border, which is an ancestor
			// of that overlay, so it shows.
			const TSharedRef<SWidget> NameContentWidget =
				SNew(SAnimDetailsPropertySelectionBorder, *ProxyManager, ChildHandle)
				.NavigateToWidget(ValueWidget)
				[
					SNew(STextBlock)
					.Text(PropertyDisplayText)
					.Font(FAppStyle::GetFontStyle("PropertyWindow.NormalFont"))
				];
			if (!CombineModeTooltip.IsEmpty())
			{
				NameContentWidget->SetToolTipText(CombineModeTooltip);
			}

			InStructBuilder.AddProperty(ChildHandle)
				.CustomWidget()
				.NameContent()
				.HAlign(HAlign_Fill)
				.VAlign(VAlign_Fill)
				[
					NameContentWidget
				]
				.ValueContent()
				.HAlign(HAlign_Fill)
				[
					SNew(SAnimDetailsPropertySelectionBorder, *ProxyManager, ChildHandle)
					.NavigateToWidget(ValueWidget)
					.RequiresModifierKeys(true)				
					[
						ValueWidget
					]
				]
				.ExtensionContent()
				[
					ChildHandle->CreateDefaultPropertyButtonWidgets()
				]
				.OverrideResetToDefault(
					FResetToDefaultOverride::Create
					(
						TAttribute<bool>::CreateSP(this, &FAnimDetailsValueCustomization::IsResetToDefaultVisible, ChildHandle.ToWeakPtr()),
						FSimpleDelegate::CreateSP(this, &FAnimDetailsValueCustomization::OnResetToDefaultClicked, ChildHandle.ToWeakPtr())
					))
				.CopyAction(
					FUIAction(
						FExecuteAction::CreateLambda([WeakChildHandle = ChildHandle->AsWeak()]
							{
								const TSharedPtr<IPropertyHandle> PropertyHandle = WeakChildHandle.IsValid() ? WeakChildHandle.Pin() : nullptr;

								FString Value;
								if (PropertyHandle.IsValid() &&
									PropertyHandle->IsValidHandle() &&
									PropertyHandle->GetValueAsFormattedString(Value, PPF_Copy) == FPropertyAccess::Success)
								{
									FPropertyEditorClipboard::ClipboardCopy(*Value);
								}
							}),
						FCanExecuteAction::CreateLambda([]()
							{
								return true;
							})
					)
				)
				.PasteAction(
					FUIAction(
						FExecuteAction::CreateLambda([WeakChildHandle = ChildHandle->AsWeak()]
							{								
								const TSharedPtr<IPropertyHandle> PropertyHandle = WeakChildHandle.IsValid() ? WeakChildHandle.Pin() : nullptr;

								FString Value;
								if (PropertyHandle.IsValid() &&
									PropertyHandle->IsValidHandle())
								{
									FString ClipboardContent;
									FPropertyEditorClipboard::ClipboardPaste(ClipboardContent);

									PropertyHandle->SetValueFromFormattedString(ClipboardContent);
								}
							}),
						FCanExecuteAction::CreateLambda([]()
							{
								const bool bShiftDown = FSlateApplication::Get().GetModifierKeys().IsShiftDown();
								return !bShiftDown;
							})
					)
				);
		}

		ChildContentVisibilityHandler = MakeUnique<Private::FAnimDetailsChildWidgetVisiblityHandler>(InStructPropertyHandle, ChildContentWidgets);
	}

	void FAnimDetailsValueCustomization::MakeHeaderRow(TSharedRef<IPropertyHandle>& InStructPropertyHandle, FDetailWidgetRow& InRow)
	{
		constexpr TCHAR ShowOnlyInnerPropertiesMetaDataName[] = TEXT("ShowOnlyInnerProperties");
		bool bShowHeader = !InStructPropertyHandle->HasMetaData(ShowOnlyInnerPropertiesMetaDataName);
		if (!bShowHeader || 
			IsStructPropertyHiddenByFilter(InStructPropertyHandle))
		{
			return;
		}

		StructPropertyHandle = InStructPropertyHandle;

		const bool bHasMultipleChildHandles = SortedChildHandles.Num() > 1;

		if (bHasMultipleChildHandles
			&& GetDefault<UAnimDetailsSettings>()->bExpandTransformProperties
			&& ShouldUseTransformPropertyExpansion(InStructPropertyHandle))
		{
			InRow.ShouldAutoExpand(true);
		}

		// Make enough space for each child handle
		const float DesiredWidth = 125.f * SortedChildHandles.Num();

		TSharedPtr<SHorizontalBox> HorizontalBox;

		InRow.NameContent()
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					MakePropertyNameWidget(InStructPropertyHandle)
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.f, 0.f, 0.f, 0.f)
				[
					MakeRotationOrderWidget(InStructPropertyHandle)
				]
			]
			.PasteAction(FUIAction(
				FExecuteAction::CreateLambda([]()
					{
						checkNoEntry();
					}),
				FCanExecuteAction::CreateLambda([]() 
					{ 
						return false; 
					}))
			)
			.ValueContent()
			.MinDesiredWidth(DesiredWidth)
			.MaxDesiredWidth(DesiredWidth)
			[
				SAssignNew(HorizontalBox, SHorizontalBox)
				.Visibility(this, &FAnimDetailsValueCustomization::GetVisibilityFromExpansionState)
				.IsEnabled(this, &FMathStructCustomization::IsValueEnabled, StructPropertyHandle.ToWeakPtr())
			]
			.OverrideResetToDefault(
				FResetToDefaultOverride::Create
				(
					TAttribute<bool>::CreateSP(this, &FAnimDetailsValueCustomization::IsResetToDefaultVisible, StructPropertyHandle.ToWeakPtr()),
					FSimpleDelegate::CreateSP(this, &FAnimDetailsValueCustomization::OnResetToDefaultClicked, StructPropertyHandle.ToWeakPtr())
				));

		// Create inline children if collapsed, the children can only be selected in the property value row
		for (int32 ChildIndex = 0; ChildIndex < SortedChildHandles.Num(); ++ChildIndex)
		{
			TSharedRef<IPropertyHandle> ChildHandle = SortedChildHandles[ChildIndex];
			FProperty* Property = ChildHandle->GetProperty();
			if (!Property)
			{
				continue;
			}

			const TSharedRef<SWidget> ChildWidget = MakeChildWidget(InStructPropertyHandle, ChildHandle);

			// Always display childs in the struct row but disable them if they're filtered out
			if (IsChildPropertyHiddenByFilter(ChildHandle))
			{
				ChildWidget->SetEnabled(false);
				ChildWidget->SetToolTipText(LOCTEXT("PropertyNotInFilterTooltip", "Excluded by search"));
			}

			const bool bLastChild = SortedChildHandles.Num() - 1 == ChildIndex;
			if (ChildHandle->GetPropertyClass() == FBoolProperty::StaticClass())
			{
				HorizontalBox->AddSlot()
					.Padding(FMargin(0.f, 2.f, bLastChild ? 0.f : 3.f, 2.f))
					.AutoWidth()  // keep the check box slots small
					[
						ChildWidget
					];
			}
			else
			{
				if (ChildHandle->GetPropertyClass() == FDoubleProperty::StaticClass())
				{
					NumericEntryBoxWidgetList.Add(ChildWidget);
				}

				HorizontalBox->AddSlot()
					.Padding(FMargin(0.f, 2.f, bLastChild ? 0.f : 3.f, 2.f))
					[
						ChildWidget
					];
			}
		}
	}

	TSharedRef<SWidget> FAnimDetailsValueCustomization::MakePropertyNameWidget(const TSharedRef<IPropertyHandle>& InStructPropertyHandle) const
	{
		TArray<UObject*> OuterObjects;
		InStructPropertyHandle->GetOuterObjects(OuterObjects);

		// Show how a layered rig applies this control, so the exposed value is not a mystery.
		const FText CombineModeTooltip = UAnimDetailsProxyBase::GetLayeredCombineModeTooltip(OuterObjects);

		uint32 NumChildren;
		InStructPropertyHandle->GetNumChildren(NumChildren);

		// For properties with only one child, display the control name instead of the struct property name
		if (NumChildren == 1)
		{
			const UAnimDetailsProxyBase* OuterProxy = OuterObjects.IsEmpty() ? nullptr : Cast<UAnimDetailsProxyBase>(OuterObjects[0]);
			if (OuterProxy)
			{
				return
					SNew(STextBlock)
					.Text(OuterProxy->GetDisplayNameText())
					.ToolTipText(CombineModeTooltip)
					.Font(FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont"));
			}
		}

		if (!CombineModeTooltip.IsEmpty())
		{
			return InStructPropertyHandle->CreatePropertyNameWidget(FText::GetEmpty(), CombineModeTooltip);
		}

		return InStructPropertyHandle->CreatePropertyNameWidget();
	}

	struct FRotationOrderOption
	{
		/** The euler rotation order this entry selects, or unset for "Default" (follow the rig's authored order). */
		TOptional<EEulerRotationOrder> Order;

		/** The text shown for this entry. */
		FText Label;
	};

	namespace Private
	{
		static FText GetRotationOrderLabel(const TOptional<EEulerRotationOrder>& InOrder)
		{
			if (!InOrder.IsSet())
			{
				return LOCTEXT("RotationOrderDefault", "Default");
			}
			return StaticEnum<EEulerRotationOrder>()->GetDisplayNameTextByValue(static_cast<int64>(InOrder.GetValue()));
		}

		static TSharedPtr<ISequencer> GetActiveSequencer()
		{
			FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
			UAnimDetailsProxyManager* ProxyManager = EditMode ? EditMode->GetAnimDetailsProxyManager() : nullptr;
			return ProxyManager ? ProxyManager->GetSequencer() : nullptr;
		}

		static UMovieSceneControlRigParameterTrack* GetTrackForProxy(const UAnimDetailsProxyBase* InProxy)
		{
			UControlRig* ControlRig = InProxy ? InProxy->GetControlRig() : nullptr;
			if (!ControlRig)
			{
				return nullptr;
			}

			const TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
			if (!Sequencer)
			{
				return nullptr;
			}

			return FControlRigSequencerHelpers::FindControlRigTrack(Sequencer->GetFocusedMovieSceneSequence(), ControlRig);
		}

		// Gathers the current override across all selected controls. Returns false when they disagree ("Multiple
		// Values"); otherwise OutCommonOrder holds the shared override (unset means "Default").
		static bool TryGetCommonRotationOrderOverride(const TSharedPtr<IPropertyHandle>& InStructPropertyHandle, TOptional<EEulerRotationOrder>& OutCommonOrder)
		{
			if (!InStructPropertyHandle.IsValid())
			{
				return false;
			}

			TArray<UObject*> OuterObjects;
			InStructPropertyHandle->GetOuterObjects(OuterObjects);

			bool bFound = false;
			TOptional<EEulerRotationOrder> Common;
			for (const UObject* OuterObject : OuterObjects)
			{
				const UAnimDetailsProxyBase* Proxy = Cast<const UAnimDetailsProxyBase>(OuterObject);
				const UMovieSceneControlRigParameterTrack* Track = GetTrackForProxy(Proxy);
				if (!Track || !Proxy)
				{
					continue;
				}

				const TOptional<EEulerRotationOrder> Override = Track->GetControlRotationOrderOverride(Proxy->GetControlName());
				if (!bFound)
				{
					Common = Override;
					bFound = true;
				}
				else if (Common != Override)
				{
					return false;
				}
			}

			OutCommonOrder = Common;
			return bFound;
		}

		// True when any selected control's effective order (the override, or the asset default when unset) differs from
		// the rig's authored default, i.e. an actual override is in effect.
		static bool IsAnyRotationOrderOverridden(const TSharedPtr<IPropertyHandle>& InStructPropertyHandle)
		{
			if (!InStructPropertyHandle.IsValid())
			{
				return false;
			}

			TArray<UObject*> OuterObjects;
			InStructPropertyHandle->GetOuterObjects(OuterObjects);

			for (const UObject* OuterObject : OuterObjects)
			{
				const UAnimDetailsProxyBase* Proxy = Cast<const UAnimDetailsProxyBase>(OuterObject);
				const UMovieSceneControlRigParameterTrack* Track = GetTrackForProxy(Proxy);
				if (!Track || !Proxy)
				{
					continue;
				}

				const FName ControlName = Proxy->GetControlName();
				const TOptional<EEulerRotationOrder> AssetDefault = Track->GetControlRotationOrderAssetDefault(ControlName);
				const TOptional<EEulerRotationOrder> Override = Track->GetControlRotationOrderOverride(ControlName);
				const TOptional<EEulerRotationOrder> Effective = Override.IsSet() ? Override : AssetDefault;
				if (Effective != AssetDefault)
				{
					return true;
				}
			}

			return false;
		}
	}

	TSharedRef<SWidget> FAnimDetailsValueCustomization::MakeRotationOrderWidget(const TSharedRef<IPropertyHandle>& InStructPropertyHandle)
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(InStructPropertyHandle->GetProperty());
		if (!StructProperty || StructProperty->Struct != FAnimDetailsRotation::StaticStruct())
		{
			return SNullWidget::NullWidget;
		}

		if (!CVarControlRigHierarchyEnableRotationOrder.GetValueOnAnyThread())
		{
			return SNullWidget::NullWidget;
		}

		TArray<UObject*> OuterObjects;
		InStructPropertyHandle->GetOuterObjects(OuterObjects);
		const UAnimDetailsProxyBase* Proxy = OuterObjects.IsEmpty() ? nullptr : Cast<UAnimDetailsProxyBase>(OuterObjects[0]);
		const UControlRig* ControlRig = Proxy ? Proxy->GetControlRig() : nullptr;

		// Additive rigs clear bUsePreferredEulerAngles and bypass the preferred euler rotation order path, so an
		// override could never take effect on one.
		if (!ControlRig || ControlRig->IsAdditive() || !Private::GetTrackForProxy(Proxy))
		{
			return SNullWidget::NullWidget;
		}

		if (RotationOrderOptions.IsEmpty())
		{
			RotationOrderOptions.Add(MakeShared<FRotationOrderOption>(FRotationOrderOption{ TOptional<EEulerRotationOrder>(), Private::GetRotationOrderLabel(TOptional<EEulerRotationOrder>()) }));

			const UEnum* Enum = StaticEnum<EEulerRotationOrder>();
			for (int32 EnumEntryIndex = 0; EnumEntryIndex < Enum->NumEnums(); ++EnumEntryIndex)
			{
				if (Enum->HasMetaData(TEXT("Hidden"), EnumEntryIndex) ||
					Enum->GetNameStringByIndex(EnumEntryIndex).EndsWith(TEXT("_MAX")))
				{
					continue;
				}

				const EEulerRotationOrder Order = static_cast<EEulerRotationOrder>(Enum->GetValueByIndex(EnumEntryIndex));
				RotationOrderOptions.Add(MakeShared<FRotationOrderOption>(FRotationOrderOption{ Order, Private::GetRotationOrderLabel(Order) }));
			}
		}

		return
			SNew(SComboBox<TSharedPtr<FRotationOrderOption>>)
			.OptionsSource(&RotationOrderOptions)
			.OnGenerateWidget(this, &FAnimDetailsValueCustomization::OnGenerateRotationOrderOption)
			.OnSelectionChanged(this, &FAnimDetailsValueCustomization::OnRotationOrderSelectionChanged)
			.ToolTipText(this, &FAnimDetailsValueCustomization::GetRotationOrderButtonToolTip)
			[
				SNew(STextBlock)
				.Text(this, &FAnimDetailsValueCustomization::GetRotationOrderButtonText)
				.Font(this, &FAnimDetailsValueCustomization::GetRotationOrderButtonFont)
			];
	}

	TSharedRef<SWidget> FAnimDetailsValueCustomization::OnGenerateRotationOrderOption(TSharedPtr<FRotationOrderOption> InOption) const
	{
		return
			SNew(STextBlock)
			.Text(InOption.IsValid() ? InOption->Label : FText::GetEmpty())
			.Font(FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont"));
	}

	void FAnimDetailsValueCustomization::OnRotationOrderSelectionChanged(TSharedPtr<FRotationOrderOption> InOption, ESelectInfo::Type InSelectInfo)
	{
		if (!InOption.IsValid() ||
			InSelectInfo == ESelectInfo::Direct ||
			!StructPropertyHandle.IsValid())
		{
			return;
		}

		TArray<UObject*> OuterObjects;
		StructPropertyHandle->GetOuterObjects(OuterObjects);

		const FScopedTransaction Transaction(LOCTEXT("SetRotationOrderTransaction", "Set Control Rotation Order"));

		for (UObject* OuterObject : OuterObjects)
		{
			const UAnimDetailsProxyBase* Proxy = Cast<UAnimDetailsProxyBase>(OuterObject);
			UMovieSceneControlRigParameterTrack* Track = Private::GetTrackForProxy(Proxy);
			const UControlRig* ControlRig = Proxy ? Proxy->GetControlRig() : nullptr;
			if (!Track || !ControlRig || ControlRig->IsAdditive())
			{
				continue;
			}

			Track->SetControlExplicitRotationOrder(Proxy->GetControlName(), InOption->Order);
		}

		if (const TSharedPtr<ISequencer> Sequencer = Private::GetActiveSequencer())
		{
			Sequencer->RequestEvaluate();
		}
	}

	FText FAnimDetailsValueCustomization::GetRotationOrderButtonText() const
	{
		TOptional<EEulerRotationOrder> CommonOrder;
		if (!Private::TryGetCommonRotationOrderOverride(StructPropertyHandle, CommonOrder))
		{
			return LOCTEXT("MultipleRotationOrdersText", "Multiple Values");
		}

		return Private::GetRotationOrderLabel(CommonOrder);
	}

	FSlateFontInfo FAnimDetailsValueCustomization::GetRotationOrderButtonFont() const
	{
		return Private::IsAnyRotationOrderOverridden(StructPropertyHandle)
			? FCoreStyle::GetDefaultFontStyle("Bold", 10)
			: FCoreStyle::GetDefaultFontStyle("Regular", 10);
	}

	FText FAnimDetailsValueCustomization::GetRotationOrderButtonToolTip() const
	{
		return Private::IsAnyRotationOrderOverridden(StructPropertyHandle)
			? LOCTEXT("RotationOrderOverrideTooltip", "The rotation order overrides the control rig's authored order for the selected control(s).")
			: LOCTEXT("RotationOrderDefaultTooltip", "The rotation order matches the control rig's authored order for the selected control(s).");
	}

	TSharedRef<SWidget> FAnimDetailsValueCustomization::MakeChildWidget(
		TSharedRef<IPropertyHandle>& StructurePropertyHandle,
		TSharedRef<IPropertyHandle>& PropertyHandle)
	{
		const FProperty* Property = PropertyHandle->GetProperty();

		if (!Property)
		{
			return SNullWidget::NullWidget;
		}

		const FName PropertyName = Property->GetFName();
		const FFieldClass* PropertyClass = PropertyHandle->GetPropertyClass();
		const FLinearColor LabelColor = GetColorFromProperty(PropertyName);
		const TSharedRef<SWidget> Label = SAnimDetailsValueNumeric<double>::BuildNarrowColorLabel(LabelColor);

		if (PropertyClass == FDoubleProperty::StaticClass())
		{
			return
				SNew(SAnimDetailsValueNumeric<double>, PropertyHandle)
				.IsEnabled(this, &FMathStructCustomization::IsValueEnabled, PropertyHandle.ToWeakPtr())
				.LabelPadding(FMargin(3))
				.LabelLocation(SAnimDetailsValueNumeric<double>::ELabelLocation::Inside)
				.Label()
				[
					Label
				];
		}
		else if (PropertyClass == FInt64Property::StaticClass())
		{
			return
				SNew(SAnimDetailsValueNumeric<int64>, PropertyHandle)
				.IsEnabled(this, &FMathStructCustomization::IsValueEnabled, PropertyHandle.ToWeakPtr())
				.LabelPadding(FMargin(3))
				.LabelLocation(SAnimDetailsValueNumeric<int64>::ELabelLocation::Inside)
				.Label()
				[
					Label
				];
		}
		else if (PropertyClass == FBoolProperty::StaticClass())
		{
			return
				SNew(SAnimDetailsValueBoolean, PropertyHandle)
				.IsEnabled(this, &FMathStructCustomization::IsValueEnabled, PropertyHandle.ToWeakPtr());
		}

		ensureMsgf(false, TEXT("Unsupported property class, cannot create an Anim Detail Values customization."));
		return SNullWidget::NullWidget;
	}

	bool FAnimDetailsValueCustomization::IsStructPropertyHiddenByFilter(const TSharedRef<class IPropertyHandle>& InStructPropertyHandle) const
	{
		FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		UAnimDetailsProxyManager* ProxyManager = EditMode ? EditMode->GetAnimDetailsProxyManager() : nullptr;

		return 
			ProxyManager && 
			!ProxyManager->GetAnimDetailsFilter().ContainsStructProperty(InStructPropertyHandle);
	}

	bool FAnimDetailsValueCustomization::IsChildPropertyHiddenByFilter(const TSharedRef<IPropertyHandle>& InPropertyHandle) const
	{
		FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		UAnimDetailsProxyManager* ProxyManager = EditMode ? EditMode->GetAnimDetailsProxyManager() : nullptr;

		return
			ProxyManager &&
			!ProxyManager->GetAnimDetailsFilter().ContainsProperty(InPropertyHandle);
	}

	EVisibility FAnimDetailsValueCustomization::GetVisibilityFromExpansionState() const
	{
		const bool bExpanded = StructPropertyHandle.IsValid() && StructPropertyHandle->IsExpanded();
		return bExpanded ? EVisibility::Collapsed : EVisibility::Visible;
	}

	FLinearColor FAnimDetailsValueCustomization::GetColorFromProperty(const FName& PropertyName) const
	{
		if (PropertyName == GET_MEMBER_NAME_CHECKED(FAnimDetailsVector2D, X) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(FAnimDetailsLocation, LX) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(FAnimDetailsRotation, RX) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(FAnimDetailsScale, SX))
		{
			return SNumericEntryBox<double>::RedLabelBackgroundColor;
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(FAnimDetailsVector2D, Y) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(FAnimDetailsLocation, LY) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(FAnimDetailsRotation, RY) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(FAnimDetailsScale, SY))
		{
			return SNumericEntryBox<double>::GreenLabelBackgroundColor;
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(FAnimDetailsLocation, LZ) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(FAnimDetailsRotation, RZ) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(FAnimDetailsScale, SZ))
		{
			return SNumericEntryBox<double>::BlueLabelBackgroundColor;
		}

		return FLinearColor::White;
	}

	bool FAnimDetailsValueCustomization::IsResetToDefaultVisible(const TWeakPtr<IPropertyHandle> WeakPropertyHandle) const
	{
		const TSharedPtr<IPropertyHandle> PropertyHandle = WeakPropertyHandle.IsValid() ? WeakPropertyHandle.Pin() : nullptr;
		const FProperty* Property = PropertyHandle.IsValid() ? PropertyHandle->GetProperty() : nullptr;
		if (!PropertyHandle.IsValid() ||
			!Property)
		{
			return false;
		}

		const FName PropertyName = Property->GetFName();

		TArray<UObject*> OuterObjects;
		PropertyHandle->GetOuterObjects(OuterObjects);

		return Algo::AnyOf(OuterObjects,
			[&PropertyName](const UObject* OuterObject)
			{
				if (const UAnimDetailsProxyBase* Proxy = Cast<const UAnimDetailsProxyBase>(OuterObject))
				{
					return Proxy && !Proxy->HasDefaultValue(PropertyName);
				}

				return false;
			});
	}

	void FAnimDetailsValueCustomization::OnResetToDefaultClicked(const TWeakPtr<IPropertyHandle> WeakPropertyHandle)
	{
		const TSharedPtr<IPropertyHandle> PropertyHandle = WeakPropertyHandle.IsValid() ? WeakPropertyHandle.Pin() : nullptr;
		const FProperty* Property = PropertyHandle.IsValid() ? PropertyHandle->GetProperty() : nullptr;
		if (!PropertyHandle.IsValid() ||
			!Property)
		{
			return;
		}

		const FName PropertyName = Property->GetFName();

		TArray<UObject*> OuterObjects;
		PropertyHandle->GetOuterObjects(OuterObjects);

		const FScopedTransaction ResetValueToDefaultTransaction(LOCTEXT("ResetValueToDefaultTransaction", "Reset Value To Default"));

		// Reset all then Propagate all values so all is evaluated in the new state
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

	bool FAnimDetailsValueCustomization::ShouldUseTransformPropertyExpansion(const TSharedRef<IPropertyHandle>& InStructPropertyHandle)
	{
		const FStructProperty* const StructProperty = CastField<FStructProperty>(InStructPropertyHandle->GetProperty());
		if (StructProperty && StructProperty->Struct)
		{
			return StructProperty->Struct == FAnimDetailsLocation::StaticStruct()
				|| StructProperty->Struct == FAnimDetailsRotation::StaticStruct()
				|| StructProperty->Struct == FAnimDetailsScale::StaticStruct();
		}
		return false;
	}

}

#undef LOCTEXT_NAMESPACE
