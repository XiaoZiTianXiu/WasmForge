// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customizations/UAFLayerDetailCustomization.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailPropertyRow.h"
#include "PropertyHandle.h"
#include "Layers/LayeringEditorUtils.h"
#include "Layers/UAFLayer.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UAFLayerDetailCustomization"

namespace UE::UAF::LayeringEditor
{
	TSharedRef<IDetailCustomization> FUAFLayerDetailCustomization::MakeInstance()
	{
		return MakeShared<FUAFLayerDetailCustomization>();
	}

	void FUAFLayerDetailCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
	{
		const TSharedRef<IPropertyHandle> RoleHandle = DetailBuilder.GetProperty(TEXT("LayerMakeDynamicAdditiveRole"));
		const TSharedRef<IPropertyHandle> CounterpartHandle = DetailBuilder.GetProperty(TEXT("AdditiveCounterCachedPoseName"));

		if (!RoleHandle->IsValidHandle() || !CounterpartHandle->IsValidHandle())
		{
			return;
		}

		// Read the role live so the label tracks edits from either this panel or the SLayer widget.
		const auto GetLayerAdditiveRole = [RoleHandle]
		{
			uint8 RawRole = static_cast<uint8>(EUAFMakeDynamicAdditivePoseRole::Source);
			RoleHandle->GetValue(RawRole);
			return static_cast<EUAFMakeDynamicAdditivePoseRole>(RawRole);
		};

		// Edit the row in place to keep its AdvancedDisplay placement and default value editor.
		if (IDetailPropertyRow* CounterpartRow = DetailBuilder.EditDefaultProperty(CounterpartHandle))
		{
			TSharedPtr<SWidget> NameWidget;
			TSharedPtr<SWidget> ValueWidget;
			FDetailWidgetRow DefaultRow;
			CounterpartRow->GetDefaultWidgets(NameWidget, ValueWidget, DefaultRow);

			CounterpartRow->CustomWidget()
			.NameContent()
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text_Lambda([GetLayerAdditiveRole] { return FUAFLayeringEditorUtils::GetAdditiveCounterpartLabel(GetLayerAdditiveRole()); })
				.ToolTipText_Lambda([GetLayerAdditiveRole] { return FUAFLayeringEditorUtils::GetAdditiveCounterpartToolTip(GetLayerAdditiveRole()); })
			]
			.ValueContent()
			[
				ValueWidget.ToSharedRef()
			];
		}
	}
}

#undef LOCTEXT_NAMESPACE
