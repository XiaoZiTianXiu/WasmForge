// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

namespace UE::UAF::Editor
{

class SModuleEventPicker : public SCompoundWidget
{
public:
	using FOnEventPicked = TDelegate<void(FName InEventName)>;
	using FOnGetSelectedEvent = TDelegate<FName()>;

	SLATE_BEGIN_ARGS(SModuleEventPicker) {}

	SLATE_ARGUMENT(TArray<UObject*>, ContextObjects)

	SLATE_EVENT(FOnEventPicked, OnEventPicked)

	SLATE_EVENT(FOnGetSelectedEvent, OnGetSelectedEvent)

	SLATE_ARGUMENT(FName, InitiallySelectedEvent)

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	void RefreshEntries();

	// Names to be displayed in the combo box
	TArray<TSharedPtr<FName>> EventNamesSource;

	TArray<TWeakObjectPtr<UObject>> ContextObjects;
};

}
