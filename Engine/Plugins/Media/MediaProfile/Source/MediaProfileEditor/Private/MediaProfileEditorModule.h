// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMediaProfileEditorModule.h"

class FExtender;

class FMediaProfileEditorModule : public IMediaProfileEditorModule
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;
    
    virtual TSharedPtr<FExtender> GetMediaProfileMenuExtender() const override { return MediaProfileMenuExtender; }
    
private:
    TSharedPtr<FExtender> MediaProfileMenuExtender;
};
