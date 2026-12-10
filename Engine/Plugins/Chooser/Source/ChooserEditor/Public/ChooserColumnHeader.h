// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "ObjectChooserWidgetFactories.h"
#include "Templates/Function.h"
#include "Widgets/SWidget.h"

class IHasContextClass;
class UChooserTable;
struct FChooserColumnBase;
struct FInstancedStruct;


namespace UE::ChooserEditor
{
	// Identifies one chooser parameter slot to MakeParameterBindingWidget.
	struct FParameterBindingWidgetArgs
	{
		// Transacted on when the menu writes a new binding.
		UObject* TransactionObject = nullptr;

		// Parameter base struct whose registered implementations the menu will offer.
		const UStruct* ParameterBaseType = nullptr;

		// The slot the chosen implementation is written into.
		FInstancedStruct* Parameter = nullptr;

		// Resolved on demand, and used in preference to Parameter when set. For callers whose slot
		// can move while the widget lives - a details panel customization editing a property bag
		// has its storage reallocated whenever the bag is rebuilt.
		TFunction<FInstancedStruct*()> GetParameter;

		// Resolved when the menu is opened rather than up front, for callers whose context
		// owner depends on another value the user can still change.
		TFunction<const IHasContextClass*()> GetContextOwner;

		// Called after the menu has written a new binding.
		TFunction<void()> BindingChanged;

		// Whether the chooser reads or writes the parameter. Menu creators offer only bindings that suit it.
		EChooserParameterAccess Access = EChooserParameterAccess::Read;
	};

	// Combo button which shows the implementation currently bound to a chooser parameter and
	// offers the registered alternatives for its base type.
	CHOOSEREDITOR_API TSharedRef<SWidget> MakeParameterBindingWidget(const FParameterBindingWidgetArgs& InArgs);

	CHOOSEREDITOR_API TSharedRef<SWidget> MakeColumnHeaderWidget(UChooserTable* Chooser, FChooserColumnBase* Column, const FText& ColumnName,const FText& ColumnTooltip, const FSlateBrush* ColumnIcon, TSharedPtr<SWidget> DebugWidget, FChooserWidgetValueChanged ValueChanged = FChooserWidgetValueChanged());
}
