// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "status/Defs.h"

#include <cstddef>

namespace sc {

struct SCAPI StatusCode {
    int code;
    const char* message;
};

inline bool operator==(const StatusCode& lhs, const StatusCode& rhs) {
    return (lhs.code == rhs.code);
}

inline bool operator!=(const StatusCode& lhs, const StatusCode& rhs) {
    return !(lhs == rhs);
}

}  // namespace sc
