// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNERuntimeLiteRTModelDataFactory.h"

#include "Editor.h"
#include "NNEModelData.h"
#include "Subsystems/ImportSubsystem.h"

UNNERuntimeLiteRTModelDataFactory::UNNERuntimeLiteRTModelDataFactory(const FObjectInitializer& ObjectInitializer)
	: UFactory(ObjectInitializer)
{
	bCreateNew = false;
	bEditorImport = true;
	SupportedClass = UNNEModelData::StaticClass();
	ImportPriority = DefaultImportPriority;
	Formats.Add(TEXT("tflite;TensorFlow Lite Flatbuffer Format"));
}

UObject* UNNERuntimeLiteRTModelDataFactory::FactoryCreateBinary(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, const TCHAR* Type, const uint8*& Buffer, const uint8* BufferEnd, FFeedbackContext* Warn)
{
	GEditor->GetEditorSubsystem<UImportSubsystem>()->BroadcastAssetPreImport(this, Class, InParent, Name, Type);

	if (!Type || !Buffer || !BufferEnd || BufferEnd - Buffer <= 0)
	{
		GEditor->GetEditorSubsystem<UImportSubsystem>()->BroadcastAssetPostImport(this, nullptr);
		return nullptr;
	}

	TConstArrayView64<uint8> BufferView = MakeArrayView64(Buffer, BufferEnd - Buffer);

	UNNEModelData* ModelData = NewObject<UNNEModelData>(InParent, Class, Name, Flags);
	ModelData->Init(Type, BufferView);

	GEditor->GetEditorSubsystem<UImportSubsystem>()->BroadcastAssetPostImport(this, ModelData);
	return ModelData;
}

bool UNNERuntimeLiteRTModelDataFactory::FactoryCanImport(const FString& Filename)
{
	return Filename.EndsWith(TEXT("tflite"));
}
