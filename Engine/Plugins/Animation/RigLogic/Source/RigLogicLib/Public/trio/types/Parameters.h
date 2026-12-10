// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace trio {

enum class AccessMode {
    Read = 1,
    Write = 2,
    ReadWrite = 3
};

enum class OpenMode {
    Binary = 4,
    Text = 8
};

}  // namespace trio
