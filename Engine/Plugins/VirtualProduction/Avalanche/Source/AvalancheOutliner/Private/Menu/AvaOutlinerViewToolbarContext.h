// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "AvaOutlinerViewToolbarContext.generated.h"

class FAvaOutlinerView;

UCLASS()
class UAvaOutlinerViewToolbarContext : public UObject
{
	GENERATED_BODY()

	friend FAvaOutlinerView;

public:
	UAvaOutlinerViewToolbarContext() = default;

	TSharedPtr<FAvaOutlinerView> GetOutlinerView() const { return OutlinerViewWeak.Pin(); }

private:
	TWeakPtr<FAvaOutlinerView> OutlinerViewWeak;
};
