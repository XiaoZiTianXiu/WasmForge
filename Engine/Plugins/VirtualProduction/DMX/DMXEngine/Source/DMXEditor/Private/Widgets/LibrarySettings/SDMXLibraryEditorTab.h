// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DMXEditor.h"

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class FDMXEditor;
class UDMXLibrary;

class IDetailsView;


/** Editor for Fixture Patches */
class SDMXLibraryEditorTab
	: public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDMXLibraryEditorTab)
	{}

		SLATE_ARGUMENT(UDMXLibrary*, DMXLibrary)
	
		SLATE_ARGUMENT(TWeakPtr<FDMXEditor>, DMXEditor)

	SLATE_END_ARGS()

public:
	/** Constructs this widget */
	void Construct(const FArguments& InArgs);

private:
	/** The DMXEditor that owns this tab */
	TWeakPtr<FDMXEditor> DMXEditor;
};