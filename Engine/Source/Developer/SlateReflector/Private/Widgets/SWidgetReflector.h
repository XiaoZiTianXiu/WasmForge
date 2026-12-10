// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SlateFwd.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SUserWidget.h"
#include "Framework/Application/IWidgetReflector.h"

class FWidgetReflectorNodeBase;
class FWidgetSnapshotService;

/**
 * Widget reflector implementation.
 * User widget to enable iteration without recompilation.
 */
class SWidgetReflector
	: public SUserWidget
	, public IWidgetReflector
{
public:

	SLATE_USER_ARGS(SWidgetReflector)
	{ }
		
		SLATE_ARGUMENT(TSharedPtr<SDockTab>, ParentTab)
		SLATE_ARGUMENT(TSharedPtr<FWidgetSnapshotService>, WidgetSnapshotService)

	SLATE_END_ARGS()

	virtual void Construct( const FArguments& InArgs ) = 0;
	virtual ~SWidgetReflector() = default;

	virtual void UpdateColumnWidth(TSharedRef<FWidgetReflectorNodeBase> InItem, FName InColumn) = 0;
};

