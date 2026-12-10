// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"
#include "Tools/PropertySetTedsTypes.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UInteractiveTool;

namespace UE::ModelessTools
{
	/**
	 * Per-instance IDetailCustomization that injects modeless-tools widget
	 * overrides into the engine IDetailsView's default-built rows.
	 *
	 * One instance is registered per (PropertySetClass, OwningTool) pair via
	 * IDetailsView::RegisterInstancedCustomPropertyLayout. The customization
	 * captures a snapshot of the row's FPropertyOverrideMapColumn at
	 * registration time and walks it inside CustomizeDetails. Each entry is
	 * resolved to its FProperty via IDetailLayoutBuilder::GetProperty, then
	 * customized via EditDefaultProperty + IDetailPropertyRow::CustomWidget.
	 *
	 * Properties not present in the override map are not touched, so the
	 * engine's default rendering pipeline (RegisterCustomClassLayout,
	 * RegisterCustomPropertyTypeLayout, EditCondition, reset-to-default)
	 * applies to them unchanged.
	 *
	 * The capture is deliberately Sectioned-purpose-only: the row's override
	 * map carried through PopulatePropertySetRow already merges the Sectioned
	 * generators, but only the entries whose composed key has the .Sectioned
	 * suffix are honored here. Other surfaces (QS bar) drive their own
	 * dispatch.
	 */
	class FModelessSectionedDetailCustomization : public IDetailCustomization
	{
	public:
		static TSharedRef<IDetailCustomization> Make(
			TWeakObjectPtr<UInteractiveTool> WeakTool,
			FPropertyOverrideMapColumn OverrideMap)
		{
			return MakeShared<FModelessSectionedDetailCustomization>(
				WeakTool, MoveTemp(OverrideMap));
		}

		FModelessSectionedDetailCustomization(
			TWeakObjectPtr<UInteractiveTool> InWeakTool,
			FPropertyOverrideMapColumn InOverrideMap)
			: WeakTool(InWeakTool)
			, OverrideMap(MoveTemp(InOverrideMap))
		{}

		virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override;

	private:
		TWeakObjectPtr<UInteractiveTool> WeakTool;
		FPropertyOverrideMapColumn OverrideMap;
	};
}
