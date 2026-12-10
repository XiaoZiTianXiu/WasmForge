// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "Components/DMMaterialLayer.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

#include "DMMaterialSlotLayerAddEffectContext.generated.h"

class SDMMaterialEditor;
class UDMMaterialLayerObject;
class UToolMenu;

UCLASS(MinimalAPI)
class UDMMaterialSlotLayerAddEffectContext : public UObject
{
	GENERATED_BODY()

public:
	void SetEditorWidget(const TSharedPtr<SDMMaterialEditor>& InEditor) { EditorWidgetWeak = InEditor; }

	TSharedPtr<SDMMaterialEditor> GetEditorWidget() const { return EditorWidgetWeak.Pin(); }

	void SetLayer(UDMMaterialLayerObject* InLayer) { LayerWeak = InLayer; }

	UDMMaterialLayerObject* GetLayer() const { return LayerWeak.Get(); }

private:
	TWeakPtr<SDMMaterialEditor> EditorWidgetWeak;
	TWeakObjectPtr<UDMMaterialLayerObject> LayerWeak;
};
