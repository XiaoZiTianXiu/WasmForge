// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// uLang Compiler Public API

#pragma once

namespace uLang
{
/// Specifies whether to find only member definitions originating in the current type, or inherited, or either.
enum class EMemberOrigin
{
    Original,
    InheritedOrOriginal,
    Inherited,
};
}