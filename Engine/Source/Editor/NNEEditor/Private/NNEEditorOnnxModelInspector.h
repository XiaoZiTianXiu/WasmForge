// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

namespace UE::NNEEditor::Private::OnnxModelInspectorHelper
{
	void SetupSharedLibFunctionPointer(void* SharedLibHandle);
	void ClearSharedLibFunctionPointer();
	bool IsSharedLibFunctionPointerSetup();
	bool GetExternalDataFilePaths(TConstArrayView<uint8> ONNXData, TSet<FString>& ExternalDataFilePaths);

} // namespace UE::NNEEditor::Private::OnnxModelInspectorHelper
