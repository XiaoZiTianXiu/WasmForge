// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "ColumnWrappingContainer.h"

/**
 * Provides templates for 
 */
struct FColumnWrappingContainerTemplates
{
	/**
	* Gets the singleton instance of FColumnWrappingContainerTemplates
	*/
	static FColumnWrappingContainerTemplates& Get();

	/**
	 * Creates a TSharedRef<FColumnWrappingContainer> that will create columns on a best fit for size basis
	 */
	TSharedRef<FColumnWrappingContainer> GetBestFitColumnsWithSmallCells();
};
