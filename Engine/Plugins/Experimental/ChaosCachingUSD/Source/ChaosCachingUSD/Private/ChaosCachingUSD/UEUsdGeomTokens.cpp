// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosCachingUSD/UEUsdGeomTokens.h"

#if USE_USD_SDK

PXR_NAMESPACE_OPEN_SCOPE

UEUsdGeomTokensType::UEUsdGeomTokensType()
    : tetOrientation("tetOrientation", TfToken::Immortal)
    , tetVertexIndices("tetVertexIndices", TfToken::Immortal)
    , allTokens({
            tetOrientation,
            tetVertexIndices
        })
{}

TfStaticData<UEUsdGeomTokensType> UEUsdGeomTokens;

PXR_NAMESPACE_CLOSE_SCOPE

#endif // USE_USD_SDK
