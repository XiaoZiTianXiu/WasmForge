// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Attribute.h"
#include "Widgets/SWidget.h"
#include "Textures/SlateIcon.h"
#include "Framework/Commands/Commands.h"

class FDMXEditor;
class FExtender;
class FMenuBuilder;
class FToolBarBuilder;

class FDMXEditorToolbar : public TSharedFromThis<FDMXEditorToolbar>
{
public:
	FDMXEditorToolbar(TSharedPtr<FDMXEditor> InDMXEditor)
		: DMXEditor(InDMXEditor) {}

	void AddCompileToolbar(TSharedPtr<FExtender> Extender);

	/** Returns the current status icon for the blueprint being edited */
	FSlateIcon GetStatusImage() const;

private:
	void FillDMXLibraryToolbar(FToolBarBuilder& ToolbarBuilder);

protected:
	/** Pointer back to the blueprint editor tool that owns us */
	TWeakPtr<FDMXEditor> DMXEditor;
};

