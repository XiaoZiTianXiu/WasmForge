// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "IChooserTableViewModel.h"

class FUICommandList;
class UChooserTable;

namespace UE::ChooserEditor
{

class IChooserTableView : public SCompoundWidget
{
public:
	virtual TSharedPtr<IChooserTableViewModel> GetViewModel() = 0;
};

}
