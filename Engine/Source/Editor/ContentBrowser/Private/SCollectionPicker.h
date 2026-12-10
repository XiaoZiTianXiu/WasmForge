// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IContentBrowserSingleton.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

/**
 * A sources view designed for collection picking
 */
class SCollectionPicker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS( SCollectionPicker ){}

		/** A struct containing details about how the collection picker should behave */
		SLATE_ARGUMENT(FCollectionPickerConfig, CollectionPickerConfig)

	SLATE_END_ARGS()

	/** Constructs this widget with InArgs */
	void Construct( const FArguments& InArgs );
};
