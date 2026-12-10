// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "UObject/WeakObjectPtr.h"

class UDMMaterialComponent;
class UDMMaterialLayerObject;
class UDMMaterialSlot;
class UDMMaterialStage;
enum class EDMMaterialPropertyType : uint8;

enum class EDMMaterialEditorMode : uint8
{
	GlobalSettings,
	Properties,
	EditSlot,
	MaterialPreview
};

struct FDMMaterialEditorPage
{
	static FDMMaterialEditorPage Preview;
	static FDMMaterialEditorPage GlobalSettings;
	static FDMMaterialEditorPage Properties;

	EDMMaterialEditorMode EditorMode;
	EDMMaterialPropertyType MaterialProperty;

	bool operator==(const FDMMaterialEditorPage& InOther) const;
};

struct FDMEditorSelectionContext
{
	EDMMaterialEditorMode EditorMode = EDMMaterialEditorMode::GlobalSettings;

	bool bModeChanged = false;

	EDMMaterialPropertyType Property;

	TWeakObjectPtr<UDMMaterialSlot> Slot = nullptr;

	TWeakObjectPtr<UDMMaterialLayerObject> Layer = nullptr;

	TWeakObjectPtr<UDMMaterialComponent> Component = nullptr;

	TArray<FDMMaterialEditorPage> PageHistory;

	int32 PageHistoryActive = 0;

	int32 PageHistoryCount = 0;
};
