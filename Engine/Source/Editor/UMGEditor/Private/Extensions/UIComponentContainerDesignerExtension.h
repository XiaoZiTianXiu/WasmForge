// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DesignerExtension.h"
#include "IHasDesignerExtensibility.h"

class FUIComponentContainerDesignerExtensionFactory : public IDesignerExtensionFactory, public TSharedFromThis<FUIComponentContainerDesignerExtensionFactory>
{
public:
	FUIComponentContainerDesignerExtensionFactory() = default;
	virtual ~FUIComponentContainerDesignerExtensionFactory() = default;

	virtual TSharedRef<FDesignerExtension> CreateDesignerExtension() const override;
};

class FUIComponentContainerDesignerExtension : public FDesignerExtension
{
public:
	virtual void PreviewContentCreated(UUserWidget* PreviewWidget) override;
	virtual void PreviewContentChanged(TSharedRef<SWidget> NewContent) override;
};
