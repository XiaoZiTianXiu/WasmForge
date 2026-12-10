// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewModels/MetaSoundEditorViewModelConversionFunctions.h"

#include "Editor/EditorEngine.h"
#include "IMetaSoundGraphPanelPinFactory.h"
#include "MetasoundEditorGraphSchema.h"
#include "MetasoundEditorModule.h"
#include "Modules/ModuleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaSoundEditorViewModelConversionFunctions)

extern UNREALED_API UEditorEngine* GEditor;

bool UMetaSoundEditorViewModelConversionFunctions::IsEditorOnly() const
{
	return true;
}

UWorld* UMetaSoundEditorViewModelConversionFunctions::GetWorld() const
{
	if (HasAllFlags(RF_ClassDefaultObject))
	{
		return nullptr;
	}

	return GEditor ? GEditor->GetEditorWorldContext(false).World() : nullptr;
}

FLinearColor UMetaSoundEditorViewModelConversionFunctions::GetMetaSoundDataTypePinColor(const FName& DataType)
{
	using namespace Metasound::Editor;

	IMetasoundEditorModule& MetaSoundEditorModule = FModuleManager::GetModuleChecked<IMetasoundEditorModule>(IMetasoundEditorModule::ModuleName);
	if (const FEdGraphPinType* PinType = MetaSoundEditorModule.GetGraphPanelPinFactory()->FindPinType(DataType))
	{
		if (const UMetasoundEditorGraphSchema* Schema = GetDefault<UMetasoundEditorGraphSchema>())
		{
			return Schema->GetPinTypeColor(*PinType);
		}
	}

	return FLinearColor::Black;
}
