// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ContentSources/IContentSource.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"

#include "ContentSourcesColumns.generated.h"

/**
 * Column added to a widget row that contains a pointer to the content source the widget belongs to
 */
USTRUCT(meta = (DisplayName = "Content Source"))
struct FContentSourceColumn : public FEditorDataStorageColumn
{
	GENERATED_BODY()
	
	TWeakPtr<UE::Editor::ContentBrowser::IContentSource> ContentSource;
};