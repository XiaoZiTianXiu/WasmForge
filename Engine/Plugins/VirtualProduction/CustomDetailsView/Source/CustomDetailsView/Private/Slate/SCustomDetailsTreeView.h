// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CustomDetailsViewFwd.h"
#include "Templates/SharedPointer.h"
#include "Widgets/Views/STreeView.h"

class SCustomDetailsView;

class SCustomDetailsTreeView : public STreeView<TSharedPtr<ICustomDetailsViewItem>>
{
public:
	void SetCustomDetailsView(const TSharedRef<SCustomDetailsView>& InCustomDetailsView);
	
	//~ Begin STableViewBase
	virtual FReGenerateResults ReGenerateItems(const FGeometry& MyGeometry) override;
	//~ End STableViewBase

private:
	TWeakPtr<SCustomDetailsView> CustomDetailsViewWeak;
};
