// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaEditorBuilder.h"

class AVALANCHEEDITORCORE_API FAvaLevelEditorBuilder : public FAvaEditorBuilder
{
protected:
	//~ Begin FAvaEditorBuilder
	virtual TSharedRef<IAvaEditor> CreateEditor() override;
	//~ End FAvaEditorBuilder
};
