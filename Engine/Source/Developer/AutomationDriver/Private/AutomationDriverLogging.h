// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

class IApplicationElement;
class IElementLocator;

DECLARE_LOG_CATEGORY_EXTERN(LogAutomationDriver, Error, All);

class FAutomationDriverLogging
{
public:

	static void TooManyElementsFound(const TArray<TSharedRef<IApplicationElement>>& Elements);

	static void CannotFindElement(const TSharedPtr<IElementLocator, ESPMode::ThreadSafe>& ElementLocator);

	static void ElementNotVisible(const TSharedPtr<IElementLocator, ESPMode::ThreadSafe>& ElementLocator);

	static void ElementNotInteractable(const TSharedPtr<IElementLocator, ESPMode::ThreadSafe>& ElementLocator);

	static void ElementHasNoWindow(const TSharedPtr<IElementLocator, ESPMode::ThreadSafe>& ElementLocator);

	static void CannotClickUnhoveredElement(const TSharedPtr<IElementLocator, ESPMode::ThreadSafe>& ElementLocator);
	
	static void CannotExecuteMultipleActionSequencesInParallel();

	static void CannotUnpinActionSequenceIfNotPinned();

	static void CannotUnpinActionSequenceIfExecuting();
};
