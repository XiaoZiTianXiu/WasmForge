// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FastUpdate/SlateInvalidationWidgetHeap.h"

namespace UE
{
namespace Slate
{
namespace Private
{
#if UE_SLATE_WITH_INVALIDATIONWIDGETHEAP_DEBUGGING
	bool GSlateInvalidationWidgetHeapVerifyWidgetContains = false;
	static FAutoConsoleVariableRef CVarSlateInvalidationWidgetHeapVerifyWidgetContains(
		TEXT("Slate.InvalidationRoot.VerifyWidgetHeapContains"),
		GSlateInvalidationWidgetHeapVerifyWidgetContains,
		TEXT("Verify that the widget is not already in the list before adding it.")
	);
#endif

} // Private
} // Slate
} // UE
