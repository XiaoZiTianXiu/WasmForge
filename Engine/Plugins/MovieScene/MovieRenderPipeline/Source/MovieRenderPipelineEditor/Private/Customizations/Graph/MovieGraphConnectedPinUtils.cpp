// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customizations/Graph/MovieGraphConnectedPinUtils.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Graph/MovieGraphNode.h"
#include "Graph/MovieGraphPin.h"
#include "IDetailPropertyRow.h"
#include "PropertyHandle.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "MoviePipelineEditor"

namespace UE::MovieRenderPipelineEditor
{
	namespace
	{
		/** Edit-condition override properties are named bOverride_<PropertyName>; resolve back to the underlying pin name. */
		FName ResolvePinPropertyName(const FProperty* InProperty)
		{
			if (!InProperty)
			{
				return NAME_None;
			}

			FString PinPropertyNameString = InProperty->GetFName().ToString();
			constexpr TCHAR OverridePropertyPrefix[] = TEXT("bOverride_");
			PinPropertyNameString.RemoveFromStart(OverridePropertyPrefix, ESearchCase::CaseSensitive);
			return FName(PinPropertyNameString);
		}

		/** True when the node has a non-branch input pin with the given name and that pin is connected. */
		bool IsPinPropertyLockedByConnection(const UMovieGraphNode* InNode, const FName InPinPropertyName)
		{
			if (!InNode || InPinPropertyName.IsNone())
			{
				return false;
			}

			if (const UMovieGraphPin* Pin = InNode->GetInputPin(InPinPropertyName))
			{
				return !Pin->Properties.bIsBranch && Pin->IsConnected();
			}

			return false;
		}

		/**
		 * Builds an attribute that is true while the property's corresponding input pin is connected on its owning node.
		 * Constant-false when the node or pin cannot be resolved (including multi-select, to match the node-level behavior).
		 */
		TAttribute<bool> MakeConnectedPinLockAttribute(const TSharedRef<IPropertyHandle>& InPropertyHandle)
		{
			const FName PinPropertyName = ResolvePinPropertyName(InPropertyHandle->GetProperty());

			TArray<UObject*> OuterObjects;
			InPropertyHandle->GetOuterObjects(OuterObjects);

			// Only resolve a node when the property has a single owner; multi-select disables the lock to match the node-level behavior.
			const TWeakObjectPtr<const UMovieGraphNode> WeakNode = (OuterObjects.Num() == 1) ? Cast<UMovieGraphNode>(OuterObjects[0]) : nullptr;

			return TAttribute<bool>::CreateLambda([WeakNode, PinPropertyName]()
			{
				return IsPinPropertyLockedByConnection(WeakNode.Get(), PinPropertyName);
			});
		}
	}

	void ApplyConnectedPinLockToNodeProperties(IDetailLayoutBuilder& InDetailBuilder)
	{
		// Only apply this behavior when exactly one node is selected. Multi-select has additional limitations/workarounds.
		const TArray<TWeakObjectPtr<UMovieGraphNode>> SelectedNodes = InDetailBuilder.GetObjectsOfTypeBeingCustomized<UMovieGraphNode>();
		if (SelectedNodes.Num() != 1 || !SelectedNodes[0].IsValid())
		{
			return;
		}

		const UMovieGraphNode* Node = SelectedNodes[0].Get();
		check(Node);

		// A connected pin should disable the property and all of its child rows, so recurse to cover struct/array children too.
		auto ApplyConnectedPinLockToPropertyAndChildren = [&InDetailBuilder](const auto& Self, const TSharedRef<IPropertyHandle>& InPropertyHandle, const TAttribute<bool>& InLockedByConnectedPin) -> void
		{
			if (IDetailPropertyRow* ChildPropertyRow = InDetailBuilder.EditDefaultProperty(InPropertyHandle))
			{
				ChildPropertyRow->IsEnabled(TAttribute<bool>::CreateLambda([InLockedByConnectedPin]()
				{
					return !InLockedByConnectedPin.Get(false);
				}));
			}

			uint32 NumChildren = 0;
			if (InPropertyHandle->GetNumChildren(NumChildren) == FPropertyAccess::Success)
			{
				for (uint32 ChildIndex = 0; ChildIndex < NumChildren; ++ChildIndex)
				{
					if (TSharedPtr<IPropertyHandle> ChildHandle = InPropertyHandle->GetChildHandle(ChildIndex))
					{
						Self(Self, ChildHandle.ToSharedRef(), InLockedByConnectedPin);
					}
				}
			}
		};

		TArray<FName> CategoryNames;
		InDetailBuilder.GetCategoryNames(CategoryNames);
		for (const FName& CategoryName : CategoryNames)
		{
			// Only go through top-level categories. Subcategories are currently not supported here (EditCategory() does not
			// work properly with category names like "Foo|Bar").
			if (CategoryName.ToString().Contains(TEXT("|")))
			{
				continue;
			}

			IDetailCategoryBuilder& CategoryBuilder = InDetailBuilder.EditCategory(CategoryName);
			TArray<TSharedRef<IPropertyHandle>> CategoryProperties;
			CategoryBuilder.GetDefaultProperties(CategoryProperties);

			for (const TSharedRef<IPropertyHandle>& CategoryProperty : CategoryProperties)
			{
				const FName PinPropertyName = ResolvePinPropertyName(CategoryProperty->GetProperty());

				if (IDetailPropertyRow* PropertyRow = InDetailBuilder.EditDefaultProperty(CategoryProperty))
				{
					const TWeakObjectPtr<const UMovieGraphNode> WeakNode(Node);
					const TAttribute<bool> LockedByConnectedPin = TAttribute<bool>::CreateLambda([WeakNode, PinPropertyName]()
					{
						return IsPinPropertyLockedByConnection(WeakNode.Get(), PinPropertyName);
					});

					ApplyConnectedPinLockToPropertyAndChildren(ApplyConnectedPinLockToPropertyAndChildren, CategoryProperty, LockedByConnectedPin);

					// Add a per-row icon immediately to the left of the property name text for pins that can be connected.
					if (const UMovieGraphPin* Pin = Node->GetInputPin(PinPropertyName);
						Pin && !Pin->Properties.bIsBranch)
					{
						// Reuse any name/value widget already set up by a more-derived customization so its custom UI is preserved (and wrapped),
						// rather than replaced. Fall back to the default widgets when the row has not been customized.
						TSharedPtr<SWidget> NameWidget;
						TSharedPtr<SWidget> ValueWidget;
						if (FDetailWidgetDecl* ExistingNameWidget = PropertyRow->CustomNameWidget();
							ExistingNameWidget && (ExistingNameWidget->Widget->GetType() != FName(TEXT("SInvalidDetailWidget"))))
						{
							NameWidget = ExistingNameWidget->Widget;
						}
						if (FDetailWidgetDecl* ExistingValueWidget = PropertyRow->CustomValueWidget();
							ExistingValueWidget && (ExistingValueWidget->Widget->GetType() != FName(TEXT("SInvalidDetailWidget"))))
						{
							ValueWidget = ExistingValueWidget->Widget;
						}

						if (!NameWidget.IsValid() || !ValueWidget.IsValid())
						{
							PropertyRow->GetDefaultWidgets(NameWidget, ValueWidget, /* bAddWidgetDecoration= */ true);
						}

						const bool bHasValidNameWidget = NameWidget.IsValid() && (NameWidget->GetType() != FName(TEXT("SInvalidDetailWidget")));
						if (bHasValidNameWidget && ValueWidget.IsValid())
						{
							PropertyRow->CustomWidget(/* bShowChildren= */ true)
							.EditConditionToggleVisibility(TAttribute<EVisibility>::CreateLambda([LockedByConnectedPin]()
							{
								// While the pin is connected, hide the override checkbox so the connection icon (added to the name content below) takes its place.
								return LockedByConnectedPin.Get(false) ? EVisibility::Collapsed : EVisibility::Visible;
							}))
							.NameContent()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(2.0f, 0.0f, 5.0f, 0.0f)
								[
									SNew(SImage)
									.Image(FAppStyle::GetBrush("Graph.Pin.Connected_VarA"))
									.ColorAndOpacity(FSlateColor::UseSubduedForeground())
									.ToolTipText(LOCTEXT("ConnectedPinPropertyHint_Tooltip", "This property is disabled because its pin is connected in the graph."))
									.Visibility(TAttribute<EVisibility>::CreateLambda([LockedByConnectedPin]()
									{
										return LockedByConnectedPin.Get(false) ? EVisibility::Visible : EVisibility::Collapsed;
									}))
								]
								+ SHorizontalBox::Slot()
								.FillWidth(1.0f)
								.VAlign(VAlign_Center)
								[
									NameWidget.ToSharedRef()
								]
							]
							.ValueContent()
							[
								// While the pin is connected, the value comes from the connection, so hide the value widget entirely.
								SNew(SBox)
								.Visibility(TAttribute<EVisibility>::CreateLambda([LockedByConnectedPin]()
								{
									return LockedByConnectedPin.Get(false) ? EVisibility::Collapsed : EVisibility::Visible;
								}))
								[
									ValueWidget.ToSharedRef()
								]
							];
						}
					}
				}
			}
		}
	}

	TAttribute<bool> MakeConnectedPinEnabledAttribute(const TSharedRef<IPropertyHandle>& InPropertyHandle)
	{
		const TAttribute<bool> LockedByConnectedPin = MakeConnectedPinLockAttribute(InPropertyHandle);
		return TAttribute<bool>::CreateLambda([LockedByConnectedPin]()
		{
			return !LockedByConnectedPin.Get(false);
		});
	}

	TAttribute<EVisibility> MakeConnectedPinVisibilityAttribute(const TSharedRef<IPropertyHandle>& InPropertyHandle)
	{
		const TAttribute<bool> LockedByConnectedPin = MakeConnectedPinLockAttribute(InPropertyHandle);
		return TAttribute<EVisibility>::CreateLambda([LockedByConnectedPin]()
		{
			return LockedByConnectedPin.Get(false) ? EVisibility::Collapsed : EVisibility::Visible;
		});
	}
}

#undef LOCTEXT_NAMESPACE
