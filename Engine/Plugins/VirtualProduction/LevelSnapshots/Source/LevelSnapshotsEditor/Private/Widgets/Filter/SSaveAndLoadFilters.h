// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class UFilterLoader;
class ULevelSnapshotsEditorData;

/* Creates buttons for save & load of filters. */
class SSaveAndLoadFilters : public SCompoundWidget
{
public:
	
	SLATE_BEGIN_ARGS(SSaveAndLoadFilters)
	{}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, ULevelSnapshotsEditorData* InEditorData);

private:
	
	TSharedRef<SWidget> GenerateSaveLoadMenu();
	
	TWeakObjectPtr<ULevelSnapshotsEditorData> EditorData;
	TWeakObjectPtr<UFilterLoader> FilterLoader;
};
