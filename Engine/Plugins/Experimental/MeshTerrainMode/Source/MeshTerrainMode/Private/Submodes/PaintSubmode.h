// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Submode.h"

namespace UE::MeshTerrain
{

class FPaintSubmode : public FSubmode
{
public:
	FPaintSubmode(const TSharedPtr<FModeToolkit>& InToolkit);
	virtual ~FPaintSubmode() override = default;

	// FSubmode
	virtual FName GetName() const override;
	virtual void Activate() override;
	virtual void Deactivate() override;
	virtual void OnToolStarted(UInteractiveTool* Tool) override;

	static FName GetStaticName();
	static TSharedPtr<FUICommandInfo> GetStaticEnterSubmodeAction();
};

}