// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/ObjectPtr.h"

namespace UE::DataLink
{
	enum class EGraphCompileStatus : uint8;
}

class FUICommandList;
class UDataLinkGraphAssetEditor;
class UToolMenu;
struct FSlateIcon;
struct FToolMenuSection;

class FDataLinkGraphCompilerTool : public TSharedFromThis<FDataLinkGraphCompilerTool>
{
public:
	static void ExtendMenu(UToolMenu* InMenu);

	explicit FDataLinkGraphCompilerTool(UDataLinkGraphAssetEditor* InAssetEditor);

	void BindCommands(const TSharedRef<FUICommandList>& InCommandList);

	void Compile();

private:
	static void ExtendDynamicCompilerSection(FToolMenuSection& InSection);

	FSlateIcon GetCompileIcon() const;

	TObjectPtr<UDataLinkGraphAssetEditor> AssetEditor;

	UE::DataLink::EGraphCompileStatus LastCompiledStatus;
};

