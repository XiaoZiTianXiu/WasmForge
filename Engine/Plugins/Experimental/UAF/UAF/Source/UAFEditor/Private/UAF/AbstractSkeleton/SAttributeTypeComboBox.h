// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

namespace UE::UAF::Editor
{
	enum class EIncludeValueMapTypesFlag
	{
		None = 0,
		Bound = 1 << 0,
		Unbound = 1 << 1,
	};
	ENUM_CLASS_FLAGS(EIncludeValueMapTypesFlag)
	
	class SAttributeTypeComboBox : public SCompoundWidget
	{
	public:
		using FOnTypeSelected = TDelegate<void(const UScriptStruct* Type)>;
	
		SLATE_BEGIN_ARGS(SAttributeTypeComboBox)
			: _SelectedType(nullptr)
			, _IncludeFlags(EIncludeValueMapTypesFlag::None)
		{}
			SLATE_ATTRIBUTE(const UScriptStruct*, SelectedType)
			SLATE_EVENT(FOnTypeSelected, OnTypeSelected)
			SLATE_ARGUMENT(EIncludeValueMapTypesFlag, IncludeFlags)
		SLATE_END_ARGS()
		
		void Construct(const FArguments& InArgs);
		
	private:
		TArray<const UScriptStruct*> AvailableTypes;
		
		FOnTypeSelected OnTypeSelected;
		TAttribute<const UScriptStruct*> SelectedTypeAttribute;
		EIncludeValueMapTypesFlag IncludeFlags;
	};
}
