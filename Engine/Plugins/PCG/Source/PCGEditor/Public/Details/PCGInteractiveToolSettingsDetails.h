// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Input/Reply.h" // IWYU pragma: keep
#include "UObject/WeakObjectPtrTemplates.h"
#include "Layout/Visibility.h"

class UPCGInteractiveToolSettings;
class UPCGGraphInstance;

class FPCGInteractiveToolSettingsDetails : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	FPCGInteractiveToolSettingsDetails();
	virtual ~FPCGInteractiveToolSettingsDetails() override;

	void RegisterDelegates();
	void UnregisterDelegates();

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder) override;
private:
	void Rebuild(UObject* Object, FPropertyChangedEvent& PropertyChangedEvent);
	
	FText GetResetToolDataButtonText() const;
	EVisibility IsResetToolDataButtonVisible() const;
	FReply ResetToolData() const;

private:
	TWeakObjectPtr<UPCGInteractiveToolSettings> ToolSettings;
	TWeakPtr<IDetailLayoutBuilder> DetailLayoutBuilder;
};
