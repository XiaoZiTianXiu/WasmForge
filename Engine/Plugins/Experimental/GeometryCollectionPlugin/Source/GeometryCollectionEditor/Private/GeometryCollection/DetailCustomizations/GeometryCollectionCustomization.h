// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Input/Reply.h"
#include "Layout/Visibility.h"

enum class ECheckBoxState : uint8;

class FGeometryCollectionCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder);

private:
	bool IsApplyNeeded() const;
	FReply OnApplyChanges();
	void OnCheckStateChanged(ECheckBoxState InNewState);
	EVisibility ApplyButtonVisibility() const;

	bool bManualApplyActivated = false;

	TArray<TWeakObjectPtr<UObject>> ObjectsCustomized;
};
