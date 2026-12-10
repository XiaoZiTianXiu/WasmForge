// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "status/Status.h"

#include "status/Storage.h"

namespace sc {

StatusCode Status::get() {
    return StatusStorage::get();
}

bool Status::isOk() {
    return StatusStorage::isOk();
}

HookFunction Status::getHook() {
    return StatusStorage::getHook();
}

void Status::setHook(HookFunction hook) {
    StatusStorage::setHook(hook);
}

}  // namespace sc
