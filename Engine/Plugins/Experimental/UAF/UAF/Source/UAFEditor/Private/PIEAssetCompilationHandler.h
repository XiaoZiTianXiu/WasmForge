// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IOutOfDateAssetCompilation.h"

namespace UE::UAF::Editor
{

class FOutOfDateAssetCompilation : public PIE::IOutOfDateAssetCompilation
{
private:
	virtual bool HandleOutOfDateAssets_Internal(const FRequestPlaySessionParams& InPlaySessionParams, TArray<UObject*>& OutAssetsWithErrors) const override;
};
}
