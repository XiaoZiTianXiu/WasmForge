// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Share/DoodleEditorShareTarget.h"

namespace UE::Doodle
{

/** Saves the drawing as a Texture 2D asset */
class FShareTargetSaveAsTexture2D : public IShareTarget
{
public:
	//~ Begin IShareTarget
	virtual FShareTargetMetadata GetMetadata() const override;
	virtual bool IsCompatible(const FShareRequest& InRequest) const override;
	virtual bool Share(const FShareRequest& InRequest) override;
	//~ End IShareTarget
};

/** Saves the drawing as a PNG */
class FShareTargetSaveAsPNG : public IShareTarget
{
public:
	//~ Begin IShareTarget
	virtual FShareTargetMetadata GetMetadata() const override;
	virtual bool IsCompatible(const FShareRequest& InRequest) const override;
	virtual bool Share(const FShareRequest& InRequest) override;
	//~ End IShareTarget
};

} // UE::Doodle
