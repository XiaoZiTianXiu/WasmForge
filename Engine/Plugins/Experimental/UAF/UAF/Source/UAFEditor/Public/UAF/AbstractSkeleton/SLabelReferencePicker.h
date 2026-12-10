// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SComboButton.h"

namespace UE::UAF::Editor
{
	class SLabelReferencePicker : public SCompoundWidget
	{
	public:
		using FOnLabelSelectionChangedDelegate = TDelegate<void(const FUAFLabelReference&)>;
	
		SLATE_BEGIN_ARGS(SLabelReferencePicker)
			: _LabelRequiredType(nullptr)
		{}
			SLATE_ATTRIBUTE(FUAFLabelReference, LabelReference)
			SLATE_ARGUMENT(const UScriptStruct*, LabelRequiredType)
			SLATE_EVENT(FOnLabelSelectionChangedDelegate, OnLabelSelectionChanged)
		SLATE_END_ARGS()
		
		UAFEDITOR_API void Construct(const FArguments& InArgs);
		
	private:
		TSharedRef<SWidget> CreateMenu();
		
		TAttribute<FUAFLabelReference> LabelReference;
		const UScriptStruct* LabelRequiredType = nullptr;
		
		FOnLabelSelectionChangedDelegate OnLabelSelectionChanged;
		
		TSharedPtr<SComboButton> ComboButton;
	};
}
