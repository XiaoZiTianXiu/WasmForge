// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"
#include "Animation/MirrorDataTable.h"

class FSkeletonTreeBuilder;
class ISkeletonTree;
class IDetailLayoutBuilder;
class SWidget;
class IPropertyHandle;

class FMirrorDataTableCustomization : public IDetailCustomization
{
public:
	
	static TSharedRef<IDetailCustomization> MakeInstance();

	// IDetailCustomization interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	// End of IDetailCustomization interface

protected:
	
	TSharedPtr<FSkeletonTreeBuilder> SkeletonTreeBuilder;
	TSharedPtr<ISkeletonTree> SkeletonTree;
	TWeakObjectPtr<UMirrorDataTable> MirrorTable;
	TSharedPtr<IPropertyHandle> BoneScopeHandle;
	IDetailLayoutBuilder* DetailLayoutBuilder = nullptr;
};