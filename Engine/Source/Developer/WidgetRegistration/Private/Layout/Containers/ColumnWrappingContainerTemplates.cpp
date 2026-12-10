// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Layout/Containers/ColumnWrappingContainerTemplates.h"

#include "ColumnWrappingContainer.h"

TSharedRef<FColumnWrappingContainer> FColumnWrappingContainerTemplates::GetBestFitColumnsWithSmallCells()
{
	// TODO: extract this out into a size type
	return MakeShared<FColumnWrappingContainer>( FColumnWrappingContainerArgs{ 32 } );			
}

FColumnWrappingContainerTemplates& FColumnWrappingContainerTemplates::Get()
{
	static FColumnWrappingContainerTemplates Presets;
	return Presets;
}