// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraUIRendererEditorSettings.h"
#include "NiagaraUIRibbonRendererProperties.h"
#include "NiagaraUISpriteRendererProperties.h"
#include "NiagaraEditorModule.h"
#include "Materials/MaterialInterface.h"
#include "Modules/ModuleManager.h"

class FNiagaraUIRendererEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FNiagaraEditorModule& NiagaraEditor = FModuleManager::LoadModuleChecked<FNiagaraEditorModule>("NiagaraEditor");

		NiagaraEditor.RegisterRendererCreationInfo(FNiagaraRendererCreationInfo(
			UNiagaraUISpriteRendererProperties::StaticClass()->GetDisplayNameText(),
			FText::FromString(UNiagaraUISpriteRendererProperties::StaticClass()->GetDescription()),
			UNiagaraUISpriteRendererProperties::StaticClass()->GetClassPathName(),
			FNiagaraRendererCreationInfo::FRendererFactory::CreateLambda([](UObject* OuterEmitter)
			{
				UNiagaraUISpriteRendererProperties* NewRenderer = NewObject<UNiagaraUISpriteRendererProperties>(OuterEmitter, NAME_None, RF_Transactional);
				const UNiagaraUIRendererEditorSettings* Settings = GetDefault<UNiagaraUIRendererEditorSettings>();
				NewRenderer->Material = Cast<UMaterialInterface>(Settings->DefaultSpriteRendererMaterial.TryLoad());
				return NewRenderer;
			})));

		NiagaraEditor.RegisterRendererCreationInfo(FNiagaraRendererCreationInfo(
			UNiagaraUIRibbonRendererProperties::StaticClass()->GetDisplayNameText(),
			FText::FromString(UNiagaraUIRibbonRendererProperties::StaticClass()->GetDescription()),
			UNiagaraUIRibbonRendererProperties::StaticClass()->GetClassPathName(),
			FNiagaraRendererCreationInfo::FRendererFactory::CreateLambda([](UObject* OuterEmitter)
			{
				UNiagaraUIRibbonRendererProperties* NewRenderer = NewObject<UNiagaraUIRibbonRendererProperties>(OuterEmitter, NAME_None, RF_Transactional);
				const UNiagaraUIRendererEditorSettings* Settings = GetDefault<UNiagaraUIRendererEditorSettings>();
				NewRenderer->Material = Cast<UMaterialInterface>(Settings->DefaultRibbonRendererMaterial.TryLoad());
				return NewRenderer;
			})));
	}

	virtual void ShutdownModule() override {}
};

IMPLEMENT_MODULE(FNiagaraUIRendererEditorModule, NiagaraUIRendererEditor)
