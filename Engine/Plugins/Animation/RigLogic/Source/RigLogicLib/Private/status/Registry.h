// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "status/StatusCode.h"

#include <initializer_list>

namespace sc {

class StatusCodeRegistry {
public:
    static bool insert(std::initializer_list<StatusCode> statuses);
    static bool contains(StatusCode status);
};

}  // namespace sc
