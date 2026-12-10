// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Delegates/Delegate.h"
#include "Delegates/DelegateCombinations.h"
#include "Templates/SharedPointer.h"

#define UE_API CUSTOMDETAILSVIEW_API

class IDetailKeyframeHandler;
class IPropertyHandle;
struct FPropertyRowExtensionButton;

struct FCustomDetailsViewSequencerUtils
{
	DECLARE_DELEGATE_RetVal(TSharedPtr<IDetailKeyframeHandler>, FGetKeyframeHandlerDelegate);

	static UE_API void CreateSequencerExtensionButton(const FGetKeyframeHandlerDelegate& InKeyframeHandlerDelegate, TSharedPtr<IPropertyHandle> InPropertyHandle,
		TArray<FPropertyRowExtensionButton>& OutExtensionButtons);

	static UE_API void CreateSequencerExtensionButton(TWeakPtr<IDetailKeyframeHandler> InKeyframeHandlerWeak, TSharedPtr<IPropertyHandle> InPropertyHandle,
		TArray<FPropertyRowExtensionButton>& OutExtensionButtons);
};

#undef UE_API
