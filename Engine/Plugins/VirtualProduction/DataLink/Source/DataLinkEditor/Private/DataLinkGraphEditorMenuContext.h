// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDataLinkEditorMenuContext.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "DataLinkGraphEditorMenuContext.generated.h"

class FDataLinkGraphAssetToolkit;

UCLASS()
class UDataLinkGraphEditorMenuContext : public UObject, public IDataLinkEditorMenuContext
{
	GENERATED_BODY()

public:
	//~ Begin IDataLinkEditorMenuContext
	virtual FConstStructView FindPreviewOutputData() const override;
	virtual FString GetAssetPath() const override;
	//~ End IDataLinkEditorMenuContext

	TWeakPtr<FDataLinkGraphAssetToolkit> ToolkitWeak;
};
