// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataTableEditorUtils.h"
#include "Toolkits/AssetEditorToolkitMenuContext.h"
#include "DataTableRowMenuContext.generated.h"

class FDataTableEditor;

UCLASS()
class DATATABLEEDITOR_API UDataTableRowMenuContext : public UAssetEditorToolkitMenuContext
{
	GENERATED_BODY()
	
public:

	FDataTableEditorRowListViewDataPtr RowDataPtr;
};
