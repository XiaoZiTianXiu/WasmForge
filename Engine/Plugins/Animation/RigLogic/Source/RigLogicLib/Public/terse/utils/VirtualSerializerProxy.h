// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace terse {

template<class Serializable>
class VirtualSerializerProxy {
public:
    explicit VirtualSerializerProxy(Serializable* instance_) :
        instance{instance_} {
    }

    template<class TArchive>
    void load(TArchive& archive) {
        instance->load(archive);
    }

    template<class TArchive>
    void save(TArchive& archive) {
        instance->save(archive);
    }

private:
    Serializable* instance;
};

}  // namespace terse
