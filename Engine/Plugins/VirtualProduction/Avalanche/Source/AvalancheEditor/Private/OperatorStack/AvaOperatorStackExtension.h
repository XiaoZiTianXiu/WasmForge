// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAvaEditorExtension.h"

class SDockTab;
class SOperatorStackEditorWidget;

class FAvaOperatorStackExtension : public FAvaEditorExtension
{
public:
	UE_AVA_INHERITS(FAvaOperatorStackExtension, FAvaEditorExtension);

	FAvaOperatorStackExtension();

	TSharedPtr<SDockTab> FindOrOpenTab(bool bInOpen) const;

	//~ Begin IAvaEditorExtension
	virtual void Activate() override;
	virtual void Deactivate() override;
	virtual void RegisterTabSpawners(const TSharedRef<IAvaEditor>& InEditor) const override;
	virtual void ExtendLevelEditorLayout(FLayoutExtender& InExtender) const override;
	virtual void ExtendToolbarMenu(UToolMenu& InMenu) override;
	virtual void BindCommands(const TSharedRef<FUICommandList>& InCommandList) override;
	//~ End IAvaEditorExtension

private:
	void EnableAnimators(bool bInEnable) const;
	void OnOperatorStackSpawned(TSharedRef<SOperatorStackEditorWidget> InWidget);

	TSharedRef<FUICommandList> AnimatorCommands;
};
