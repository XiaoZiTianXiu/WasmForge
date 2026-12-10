// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FBaseAssetToolkit;
class SHorizontalBox;

namespace UE::Cameras
{

class IGameplayCamerasFamily;

class SCameraFamilyShortcutBar : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SCameraFamilyShortcutBar)
	{}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FBaseAssetToolkit>& InToolkit, const TSharedRef<IGameplayCamerasFamily>& InFamily);

private:

	void BuildShortcuts();

private:
	
	TWeakPtr<FBaseAssetToolkit> WeakToolkit;

	TSharedPtr<IGameplayCamerasFamily> Family;

	TSharedPtr<SHorizontalBox> HorizontalBox;
};

}  // namespace UE::Cameras

