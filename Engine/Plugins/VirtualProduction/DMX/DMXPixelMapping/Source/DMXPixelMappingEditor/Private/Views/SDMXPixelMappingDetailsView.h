// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class FDMXPixelMappingToolkit;
class IDetailsView;
class UObject;


class SDMXPixelMappingDetailsView
	: public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SDMXPixelMappingDetailsView) { }
	SLATE_END_ARGS()

public:
	/**
	 * Constructs the widget.
	 *
	 * @param InArgs The construction arguments.
	 */
	void Construct(const FArguments& InArgs, const TSharedPtr<FDMXPixelMappingToolkit>& InToolkit);

private:
	void OnSelectedComponentsChanged();

	/** Registers the designer specific customizations */
	void RegisterCustomizations();

	TWeakPtr<FDMXPixelMappingToolkit> WeakToolkit;

	/** The details view that is displayed */
	TSharedPtr<IDetailsView> DetailsView;

	/** Selected objects for this detail view */
	TArray<TWeakObjectPtr<UObject>> SelectedObjects;
};
