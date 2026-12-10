// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UI/Controller/TypeSelector/RCControllerTypeBase.h"
#include "Widgets/SCompoundWidget.h"

class FText;

namespace UE::RemoteControl::UI::Private
{

class SRCControllerTypeList;

class SRCControllerTypeSelector : public SCompoundWidget, public FRCControllerTypeBase
{
public:
	SLATE_BEGIN_ARGS(SRCControllerTypeSelector)
		{}
		SLATE_ARGUMENT(FOnTypeSelected, OnTypeSelected)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TArray<ItemType>& InTypes);

private:
	TSharedPtr<SRCControllerTypeList> TypeList;

	void OnFilterTextCommitted(const FText& InNewText, ETextCommit::Type InCommitInfo);
};

} // UE::RemoteControl::UI::Private
