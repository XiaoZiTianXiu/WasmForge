// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SubsonicGeneratorSourceContextCustomization.h"

#include "AudioParameter.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailGroup.h"
#include "IDetailPropertyRow.h"
#include "IPropertyTypeCustomization.h"
#include "IPropertyUtilities.h"
#include "Input/Reply.h"
#include "Misc/Attribute.h"
#include "PropertyBagDetails.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "SGeneratorSourceParameterMenu.h"
#include "Styling/AppStyle.h"
#include "StructUtils/PropertyBag.h"
#include "SubsonicGeneratorSourceParameterStore.h"
#include "UObject/NameTypes.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "GeneratorSourceContextCustomization"


namespace UE::Subsonic::Editor
{
	namespace GeneratorSourceContextPrivate
	{
		// Default group name used for sort ordering and menu pinning. Spelled identically to the engine
		// constants in SubsonicGeneratorSourceParameterStore.cpp.
		static const FLazyName DefaultGroupName("Default");

		// Writes DefaultValue into OutBag's entry under SanitizedBagName, using the setter
		// that matches the bag descriptor's type. The descriptor's ValueType (rather than
		// DefaultValue's ParamType) is the source of truth, since the descriptor was built
		// from the registry's PreferredLiteralType which is canonical for interface inputs.
		void ApplyDefaultToBag(FInstancedPropertyBag& OutBag, FName SanitizedBagName, const FAudioParameter& DefaultValue)
		{
			if (const UPropertyBag* Struct = OutBag.GetPropertyBagStruct())
			{
				if (const FPropertyBagPropertyDesc* Desc = Struct->FindPropertyDescByName(SanitizedBagName))
				{
					switch (Desc->ValueType)
					{
						case EPropertyBagPropertyType::Float:
							OutBag.SetValueFloat(SanitizedBagName, DefaultValue.FloatParam);
							break;
						case EPropertyBagPropertyType::Int32:
							OutBag.SetValueInt32(SanitizedBagName, DefaultValue.IntParam);
							break;
						case EPropertyBagPropertyType::Bool:
							OutBag.SetValueBool(SanitizedBagName, DefaultValue.BoolParam);
							break;
						case EPropertyBagPropertyType::String:
							OutBag.SetValueString(SanitizedBagName, DefaultValue.StringParam);
							break;
						case EPropertyBagPropertyType::Object:
							OutBag.SetValueObject(SanitizedBagName, DefaultValue.ObjectParam);
							break;
						default:
							break;
					}
				}
			}
		}

		// Returns true when Bag's current value under SanitizedBagName differs from the supplied
		// default. Drives the reset-to-default arrow visibility. Switches on the bag descriptor's
		// ValueType, the canonical type for the entry.
		bool IsBagValueDifferentFromDefault(const FInstancedPropertyBag& Bag, FName SanitizedBagName, const FAudioParameter& DefaultValue)
		{
			if (const UPropertyBag* Struct = Bag.GetPropertyBagStruct())
			{
				if (const FPropertyBagPropertyDesc* Desc = Struct->FindPropertyDescByName(SanitizedBagName))
				{
					switch (Desc->ValueType)
					{
						case EPropertyBagPropertyType::Float:
						{
							TValueOrError<float, EPropertyBagResult> Current = Bag.GetValueFloat(SanitizedBagName);
							return !Current.IsValid() || !FMath::IsNearlyEqual(Current.GetValue(), DefaultValue.FloatParam);
						}
						case EPropertyBagPropertyType::Int32:
						{
							TValueOrError<int32, EPropertyBagResult> Current = Bag.GetValueInt32(SanitizedBagName);
							return !Current.IsValid() || Current.GetValue() != DefaultValue.IntParam;
						}
						case EPropertyBagPropertyType::Bool:
						{
							TValueOrError<bool, EPropertyBagResult> Current = Bag.GetValueBool(SanitizedBagName);
							return !Current.IsValid() || Current.GetValue() != DefaultValue.BoolParam;
						}
						case EPropertyBagPropertyType::String:
						{
							TValueOrError<FString, EPropertyBagResult> Current = Bag.GetValueString(SanitizedBagName);
							return !Current.IsValid() || Current.GetValue() != DefaultValue.StringParam;
						}
						case EPropertyBagPropertyType::Object:
						{
							TValueOrError<UObject*, EPropertyBagResult> Current = Bag.GetValueObject(SanitizedBagName);
							return !Current.IsValid() || Current.GetValue() != DefaultValue.ObjectParam;
						}
						default:
							return false;
					}
				}
			}

			return false;
		}

		// Node builder for the FGeneratorSourceParameterStore::Parameters bag. Doubles as the
		// "Set Parameter" collapsible header: GenerateHeaderRowContent emits the label + combo
		// button, and AddChildRows lays out the per-parameter rows under it (flat for parameters
		// with no namespace, nested expandable groups for namespaced parameters). The bag's
		// FInstancedPropertyBag child handles are materialized by FPropertyBagInstanceDataDetails
		// and routed through AddChildRows so display name/tool icons can override (ex. delete, reset-to-default)
		class FSourceParameterBagDetails : public FPropertyBagInstanceDataDetails
		{
		public:
			// Aggregate of every per-instance dependency the bag-details builder needs.
			// Mirrors the parent class's FConstructParams pattern so the call site can use
			// designated-initializer syntax.
			struct FConstructParams
			{
				TSharedPtr<IPropertyHandle> BagStructProperty;
				TSharedPtr<IPropertyHandle> SourceParametersHandle;
				TSharedPtr<IPropertyUtilities> PropUtils;
				TWeakPtr<FGeneratorSourceContextCustomization> CustomizationWeak;
				FOnGetContent OnGetMenuContent;
				TAttribute<bool> IsMenuEnabled;
				FSlateFontInfo HeaderFont;
			};

			explicit FSourceParameterBagDetails(FConstructParams InParams)
				: FPropertyBagInstanceDataDetails(InParams.BagStructProperty, InParams.PropUtils, /*bInFixedLayout=*/true, /*bInAllowContainers=*/true)
				, SourceParametersHandleWeak(MoveTemp(InParams.SourceParametersHandle))
				, CustomizationWeak(MoveTemp(InParams.CustomizationWeak))
				, OnGetMenuContent(MoveTemp(InParams.OnGetMenuContent))
				, IsMenuEnabled(MoveTemp(InParams.IsMenuEnabled))
				, HeaderFont(MoveTemp(InParams.HeaderFont))
			{
			}

			virtual void GenerateHeaderRowContent(FDetailWidgetRow& NodeRow) override
			{
				NodeRow
					.FilterString(LOCTEXT("ParametersFilterText", "Parameters"))
					.NameContent()
					[
						SNew(STextBlock)
						.Font(HeaderFont)
						.Text(LOCTEXT("ParametersLabel", "Parameters"))
						.ToolTipText(LOCTEXT("ParametersTooltip", "Parameter values to set associated with the parent source's sound."))
					]
					.ValueContent()
					[
						SNew(SComboButton)
						.OnGetMenuContent(OnGetMenuContent)
						.IsEnabled(IsMenuEnabled)
						.ButtonContent()
						[
							SNew(STextBlock)
							.Font(HeaderFont)
							.Text(LOCTEXT("SetParameterButtonText", "Set Parameter..."))
							.ToolTipText(LOCTEXT("SetParametersTooltip", "Add a parameter to set associated with the source's sound."))
						]
					];
			}

			virtual void AddChildRows(IDetailChildrenBuilder& ChildBuilder, const TArray<TSharedPtr<IPropertyHandle>>& ChildProperties) override
			{
				const TSharedPtr<IPropertyHandle> SourceParametersHandle = SourceParametersHandleWeak.Pin();
				const TSharedPtr<FGeneratorSourceContextCustomization> Customization = CustomizationWeak.Pin();
				if (!SourceParametersHandle.IsValid() || !Customization.IsValid())
				{
					return;
				}

				void* StorePtr = nullptr;
				if (SourceParametersHandle->GetValueData(StorePtr) != FPropertyAccess::Success || !StorePtr)
				{
					return;
				}
				const FGeneratorSourceParameterStore* Store = static_cast<const FGeneratorSourceParameterStore*>(StorePtr);

				// ParameterInfo is keyed by the bag's sanitized property name, which matches
				// each child handle's FProperty FName. No translation map needed.
				const TMap<FName, FSourceParameterInfo>& ParamInfo = Store->GetParameterInfo();

				// Display in parameter group (Default, namespace, interface name, etc.).
				TMap<FName, TArray<TSharedPtr<IPropertyHandle>>> Grouped;
				for (const TSharedPtr<IPropertyHandle>& ChildHandle : ChildProperties)
				{
					if (!ChildHandle.IsValid() || !ChildHandle->GetProperty())
					{
						continue;
					}

					if (const FSourceParameterInfo* Info = ParamInfo.Find(ChildHandle->GetProperty()->GetFName()))
					{
						Grouped.FindOrAdd(Info->ParameterGroup).Add(ChildHandle);
					}
				}

				// Sort each group by SortOrderIndex.
				for (TPair<FName, TArray<TSharedPtr<IPropertyHandle>>>& GroupPair : Grouped)
				{
					GroupPair.Value.Sort([&ParamInfo](const TSharedPtr<IPropertyHandle>& Left, const TSharedPtr<IPropertyHandle>& Right)
					{
						const FSourceParameterInfo* LeftInfo = ParamInfo.Find(Left->GetProperty()->GetFName());
						const FSourceParameterInfo* RightInfo = ParamInfo.Find(Right->GetProperty()->GetFName());
						return LeftInfo && RightInfo && LeftInfo->SortOrderIndex < RightInfo->SortOrderIndex;
					});
				}

				// Order group emission: Default first, then everything else lexically.
				TArray<FName> GroupOrder;
				Grouped.GetKeys(GroupOrder);
				GroupOrder.Sort([](const FName& Left, const FName& Right)
				{
					if (Left == DefaultGroupName && Right != DefaultGroupName)
					{
						return true;
					}
					if (Right == DefaultGroupName && Left != DefaultGroupName)
					{
						return false;
					}
					return Left.LexicalLess(Right);
				});

				// Configures one already-added row with the display name, tooltip, reset-to-default,
				// and trash-icon overrides. Shared by the flat-group and interface-group code paths.
				// SanitizedBagName comes from the child handle's FProperty FName and is the same
				// identifier used to key into ParameterInfo and the bag.
				auto DecorateRow = [&Customization](IDetailPropertyRow& Row, FName SanitizedBagName, const FSourceParameterInfo& Info)
				{
					const FText DisplayName = Info.DisplayName.IsEmpty()
						? FText::FromName(Info.ParameterName)
						: Info.DisplayName;

					Row.DisplayName(DisplayName)
						.ToolTip(Info.Description);

					Row.OverrideResetToDefault(FResetToDefaultOverride::Create(
						FIsResetToDefaultVisible::CreateSP(
							Customization.ToSharedRef(),
							&FGeneratorSourceContextCustomization::IsResetToDefaultVisible,
							SanitizedBagName),
						FResetToDefaultHandler::CreateSP(
							Customization.ToSharedRef(),
							&FGeneratorSourceContextCustomization::OnResetToDefault,
							SanitizedBagName)));

					// Preserve the default name/value widgets and place the trash button directly
					// beside the value. The row's ExtensionContent slot is not rendered in every
					// container, so inlining the button in ValueContent guarantees it shows up.
					TSharedPtr<SWidget> NameWidget;
					TSharedPtr<SWidget> ValueWidget;
					Row.GetDefaultWidgets(NameWidget, ValueWidget);

					Row.CustomWidget(/*bShowChildren=*/true)
						.NameContent()
						[
							NameWidget.ToSharedRef()
						]
						.ValueContent()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
								.FillWidth(1.0f)
								.VAlign(VAlign_Center)
								[
									ValueWidget.ToSharedRef()
								]
							+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
								[
									SNew(SButton)
									.ButtonStyle(FAppStyle::Get(), "SimpleButton")
									.ToolTipText(LOCTEXT("RemoveParamTooltip", "Remove this parameter"))
									.OnClicked(FOnClicked::CreateSP(
										Customization.ToSharedRef(),
										&FGeneratorSourceContextCustomization::OnRemoveParameterClicked,
										SanitizedBagName))
									.ContentPadding(0.0f)
									[
										SNew(SImage)
										.Image(FAppStyle::GetBrush("Icons.Delete"))
										.ColorAndOpacity(FSlateColor::UseForeground())
									]
								]
						];
				};

				// Cache of accumulated-prefix path -> IDetailGroup* so sibling namespace
				// segments share parents (e.g. Damage.Sample and Damage.Vol both resolve
				// "Damage" to the same node). Built lazily by GetOrCreateNestedGroup.
				TMap<FName, IDetailGroup*> GroupCache;

				auto GetOrCreateNestedGroup = [&ChildBuilder, &GroupCache](FName FullNamespace) -> IDetailGroup*
				{
					if (IDetailGroup** Existing = GroupCache.Find(FullNamespace))
					{
						return *Existing;
					}

					TArray<FString> Segments;
					FullNamespace.ToString().ParseIntoArray(Segments, TEXT("."), /*InCullEmpty=*/true);
					if (Segments.IsEmpty())
					{
						return nullptr;
					}

					constexpr bool bStartExpanded = true;
					IDetailGroup* Current = nullptr;
					FString Accum;
					for (int32 Index = 0; Index < Segments.Num(); ++Index)
					{
						if (Index > 0)
						{
							Accum.AppendChar(TEXT('.'));
						}
						Accum.Append(Segments[Index]);
						const FName PrefixName(*Accum);

						if (IDetailGroup** Found = GroupCache.Find(PrefixName))
						{
							Current = *Found;
							continue;
						}

						const FText SegmentDisplay = FText::FromString(Segments[Index]);
						IDetailGroup& NewGroup = (Current == nullptr)
							? ChildBuilder.AddGroup(PrefixName, SegmentDisplay, bStartExpanded)
							: Current->AddGroup(PrefixName, SegmentDisplay, bStartExpanded);
						NewGroup.SetDisplayMode(EDetailGroupDisplayMode::Category);
						Current = &NewGroup;
						GroupCache.Add(PrefixName, Current);
					}
					return Current;
				};

				for (const FName& GroupName : GroupOrder)
				{
					TConstArrayView<TSharedPtr<IPropertyHandle>> Handles = Grouped[GroupName];

					if (GroupName.IsNone() || GroupName == DefaultGroupName)
					{
						// Default and non-namespaced parameters render flat: rows attach directly to the root
						// children builder with no collapsible category header.
						for (const TSharedPtr<IPropertyHandle>& ParamHandle : Handles)
						{
							const FName SanitizedBagName = ParamHandle->GetProperty()->GetFName();
							const FSourceParameterInfo* Info = ParamInfo.Find(SanitizedBagName);
							if (!Info)
							{
								continue;
							}
							DecorateRow(ChildBuilder.AddProperty(ParamHandle.ToSharedRef()), SanitizedBagName, *Info);
						}
						continue;
					}

					// Namespaced groups split on '.' into a nested IDetailGroup chain so a
					// parameter like "Damage.Sample.Small" renders as Damage -> Sample -> Small
					// rather than as a single flat "Damage.Sample" expander.
					IDetailGroup* DeepestGroup = GetOrCreateNestedGroup(GroupName);
					if (DeepestGroup == nullptr)
					{
						continue;
					}

					for (const TSharedPtr<IPropertyHandle>& ParamHandle : Handles)
					{
						if (ParamHandle.IsValid())
						{
							const FName SanitizedBagName = ParamHandle->GetProperty()->GetFName();
							if (const FSourceParameterInfo* Info = ParamInfo.Find(SanitizedBagName))
							{
								DecorateRow(DeepestGroup->AddPropertyRow(ParamHandle.ToSharedRef()), SanitizedBagName, *Info);
							}
						}
					}
				}
			}

		private:
			TWeakPtr<IPropertyHandle> SourceParametersHandleWeak;
			TWeakPtr<FGeneratorSourceContextCustomization> CustomizationWeak;
			FOnGetContent OnGetMenuContent;
			TAttribute<bool> IsMenuEnabled;
			FSlateFontInfo HeaderFont;
		};
	} // namespace GeneratorSourceContextPrivate

	TSharedRef<IPropertyTypeCustomization> FGeneratorSourceContextCustomization::MakeInstance()
	{
		return MakeShareable(new FGeneratorSourceContextCustomization());
	}

	void FGeneratorSourceContextCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& Utils)
	{
		StructPropertyHandle = PropertyHandle;
		PropertyUtilitiesWeak = Utils.GetPropertyUtilities();

		SoundHandle = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FGeneratorSourceContext, Sound));
		SourceParametersHandle = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FGeneratorSourceContext, SourceParameters));

		if (SoundHandle.IsValid())
		{
			SoundHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FGeneratorSourceContextCustomization::OnSoundChanged));
		}

		HeaderRow.NameContent()
		[
			PropertyHandle->CreatePropertyNameWidget()
		];
	}

	void FGeneratorSourceContextCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& Utils)
	{
		using namespace GeneratorSourceContextPrivate;
		// Sound picker: use the default property row for USoundWave asset selection.
		if (SoundHandle.IsValid())
		{
			ChildBuilder.AddProperty(SoundHandle.ToSharedRef());
		}

		if (!SourceParametersHandle.IsValid())
		{
			return;
		}

		// The bag details builder doubles as the "Set Parameter" collapsible header: its header
		// row hosts the combo button (grouped menu of candidate parameters not yet added; Default
		// parameters always shown, interface inputs only when the Sound exposes them) and its
		// child rows are the per-parameter rows below it. Collapsing the header hides everything.
		if (const TSharedPtr<IPropertyHandle> ParametersHandle = SourceParametersHandle->GetChildHandle(FGeneratorSourceParameterStore::GetParametersPropertyName()))
		{
			FSourceParameterBagDetails::FConstructParams Params
			{
				.BagStructProperty = ParametersHandle,
				.SourceParametersHandle = SourceParametersHandle,
				.PropUtils = PropertyUtilitiesWeak.Pin(),
				.CustomizationWeak = StaticCastSharedRef<FGeneratorSourceContextCustomization>(AsShared()),
				.OnGetMenuContent = FOnGetContent::CreateSP(this, &FGeneratorSourceContextCustomization::BuildSetParameterMenu),
				.IsMenuEnabled = TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateSP(this, &FGeneratorSourceContextCustomization::CanSetParameter)),
				.HeaderFont = Utils.GetRegularFont(),
			};
			ChildBuilder.AddCustomBuilder(MakeShared<FSourceParameterBagDetails>(MoveTemp(Params)));
		}
	}

	TSharedRef<SWidget> FGeneratorSourceContextCustomization::BuildSetParameterMenu()
	{
		if (!StructPropertyHandle.IsValid())
		{
			return SNullWidget::NullWidget;
		}

		void* RawPtr = nullptr;
		if (StructPropertyHandle->GetValueData(RawPtr) != FPropertyAccess::Success || !RawPtr)
		{
			return SNullWidget::NullWidget;
		}

		const FGeneratorSourceContext* Context = static_cast<const FGeneratorSourceContext*>(RawPtr);

		return SNew(SGeneratorSourceParameterMenu)
			.GroupedCandidates(Context->GetAvailableParameters())
			.OnParameterSelected(SGeneratorSourceParameterMenu::FOnParameterSelected::CreateSP(
				this, &FGeneratorSourceContextCustomization::OnSetParameter));
	}

	bool FGeneratorSourceContextCustomization::CanSetParameter()
	{
		if (!StructPropertyHandle.IsValid())
		{
			return false;
		}

		void* RawPtr = nullptr;
		if (StructPropertyHandle->GetValueData(RawPtr) != FPropertyAccess::Success || !RawPtr)
		{
			return false;
		}

		const FGeneratorSourceContext* Context = static_cast<const FGeneratorSourceContext*>(RawPtr);
		return !Context->GetAvailableParameters().IsEmpty();
	}

	void FGeneratorSourceContextCustomization::OnSoundChanged()
	{
		if (!StructPropertyHandle.IsValid())
		{
			return;
		}

		StructPropertyHandle->NotifyPreChange();

		TArray<void*> RawData;
		StructPropertyHandle->AccessRawData(RawData);
		bool bRebuilt = false;
		for (void* RawPtr : RawData)
		{
			if (FGeneratorSourceContext* Context = static_cast<FGeneratorSourceContext*>(RawPtr))
			{
				bRebuilt |= Context->RemoveStaleParameters();
			}
		}

		StructPropertyHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
		if (bRebuilt && PropertyUtilitiesWeak.IsValid())
		{
			PropertyUtilitiesWeak.Pin()->RequestForceRefresh();
		}
	}

	void FGeneratorSourceContextCustomization::OnSetParameter(FName ParamName)
	{
		if (!StructPropertyHandle.IsValid() || ParamName.IsNone())
		{
			return;
		}

		FScopedTransaction Transaction(LOCTEXT("SetParameterTransaction", "Set Parameter"));
		StructPropertyHandle->NotifyPreChange();

		TArray<void*> RawData;
		StructPropertyHandle->AccessRawData(RawData);
		bool bAdded = false;
		for (void* RawPtr : RawData)
		{
			FGeneratorSourceContext* Context = static_cast<FGeneratorSourceContext*>(RawPtr);
			if (!Context)
			{
				continue;
			}

			FGeneratorSourceParameterStore& Store = Context->SourceParameters;

			// Locate the candidate within this instance's available set (metadata + descriptor).
			const TMap<FName, TArray<FAvailableSourceParameter>> Available = Context->GetAvailableParameters();
			const FAvailableSourceParameter* Found = nullptr;
			for (const TPair<FName, TArray<FAvailableSourceParameter>>& Pair : Available)
			{
				for (const FAvailableSourceParameter& Entry : Pair.Value)
				{
					if (Entry.Info.ParameterName == ParamName)
					{
						Found = &Entry;
						break;
					}
				}
				if (Found)
				{
					break;
				}
			}
			if (!Found)
			{
				continue;
			}

			// Snapshot the default: prefer the resolved live default, fall back to the candidate's InitValue.
			FAudioParameter DefaultValue;
			if (!Context->ResolveDefaultValue(ParamName, DefaultValue))
			{
				DefaultValue = Found->InitValue;
			}

			bAdded |= Store.AddParameter(ParamName, Found->Info, Found->BagDesc, DefaultValue);
		}

		StructPropertyHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
		if (bAdded && PropertyUtilitiesWeak.IsValid())
		{
			PropertyUtilitiesWeak.Pin()->RequestForceRefresh();
		}
	}

	FReply FGeneratorSourceContextCustomization::OnRemoveParameterClicked(FName SanitizedBagName)
	{
		if (!StructPropertyHandle.IsValid() || SanitizedBagName.IsNone())
		{
			return FReply::Handled();
		}

		FScopedTransaction Transaction(LOCTEXT("RemoveParameterTransaction", "Remove Parameter"));
		StructPropertyHandle->NotifyPreChange();

		TArray<void*> RawData;
		StructPropertyHandle->AccessRawData(RawData);
		bool bRemoved = false;
		for (void* RawPtr : RawData)
		{
			FGeneratorSourceContext* Context = static_cast<FGeneratorSourceContext*>(RawPtr);
			if (!Context)
			{
				continue;
			}

			bRemoved |= Context->SourceParameters.RemoveParameter(SanitizedBagName);
		}

		StructPropertyHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
		if (bRemoved && PropertyUtilitiesWeak.IsValid())
		{
			PropertyUtilitiesWeak.Pin()->RequestForceRefresh();
		}
		return FReply::Handled();
	}

	bool FGeneratorSourceContextCustomization::IsResetToDefaultVisible(TSharedPtr<IPropertyHandle> /*PropertyHandle*/, FName SanitizedBagName)
	{
		using namespace GeneratorSourceContextPrivate;

		if (!StructPropertyHandle.IsValid() || SanitizedBagName.IsNone())
		{
			return false;
		}

		TArray<void*> RawData;
		StructPropertyHandle->AccessRawData(RawData);
		for (void* RawPtr : RawData)
		{
			const FGeneratorSourceContext* Context = static_cast<const FGeneratorSourceContext*>(RawPtr);
			if (!Context)
			{
				continue;
			}

			// ResolveDefaultValue queries the Sound asset by its unsanitized parameter name;
			// look it up via the persisted entry instead of round-tripping the sanitized form.
			const FSourceParameterInfo* Info = Context->SourceParameters.FindParameterInfo(SanitizedBagName);
			if (!Info)
			{
				continue;
			}

			FAudioParameter DefaultValue;
			if (!Context->ResolveDefaultValue(Info->ParameterName, DefaultValue))
			{
				continue;
			}

			if (IsBagValueDifferentFromDefault(Context->SourceParameters.GetConstParameters(), SanitizedBagName, DefaultValue))
			{
				return true;
			}
		}
		return false;
	}

	void FGeneratorSourceContextCustomization::OnResetToDefault(TSharedPtr<IPropertyHandle> /*PropertyHandle*/, FName SanitizedBagName)
	{
		using namespace GeneratorSourceContextPrivate;

		if (!StructPropertyHandle.IsValid() || SanitizedBagName.IsNone())
		{
			return;
		}

		FScopedTransaction Transaction(LOCTEXT("ResetParameterTransaction", "Reset Parameter to Default"));
		StructPropertyHandle->NotifyPreChange();

		TArray<void*> RawData;
		StructPropertyHandle->AccessRawData(RawData);
		for (void* RawPtr : RawData)
		{
			FGeneratorSourceContext* Context = static_cast<FGeneratorSourceContext*>(RawPtr);
			if (!Context)
			{
				continue;
			}

			const FSourceParameterInfo* Info = Context->SourceParameters.FindParameterInfo(SanitizedBagName);
			if (!Info)
			{
				continue;
			}

			FAudioParameter DefaultValue;
			if (!Context->ResolveDefaultValue(Info->ParameterName, DefaultValue))
			{
				continue;
			}

			ApplyDefaultToBag(Context->SourceParameters.GetParameters(), SanitizedBagName, DefaultValue);
		}

		StructPropertyHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
	}
} // namespace UE::Subsonic::Editor
#undef LOCTEXT_NAMESPACE
