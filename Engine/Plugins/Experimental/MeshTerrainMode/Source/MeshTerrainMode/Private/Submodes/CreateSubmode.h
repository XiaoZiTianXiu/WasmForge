// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Submode.h"

namespace UE::MeshTerrain
{

class FCreateSubmode : public FSubmode
{
public:
	FCreateSubmode(const TSharedPtr<FModeToolkit>& InToolkit);
	virtual ~FCreateSubmode() override = default;

	// FSubmode 
	virtual FName GetName() const override;
	virtual void Activate() override;
	virtual void Deactivate() override;

	static FName GetStaticName();
	static TSharedPtr<FUICommandInfo> GetStaticEnterSubmodeAction();
};

}
