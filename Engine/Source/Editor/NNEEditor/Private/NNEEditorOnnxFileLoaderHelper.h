// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

class UNNEModelData;

namespace UE::NNEEditor::Internal::OnnxFileLoaderHelper
{
	bool NNEEDITOR_API InitUNNEModelDataFromFile(UNNEModelData& ModelData, int64& ModelFileSize, const FString& Filename);

} // namespace UE::NNEEditor::Internal::OnnxFileLoaderHelper
