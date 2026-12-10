// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "genesplicer/TypeDefs.h"
#include "genesplicer/dna/Aliases.h"

namespace gs4 {

using Vec3 = Vector3;

struct ConstVec3VectorView {
    ConstArrayView<float> Xs;
    ConstArrayView<float> Ys;
    ConstArrayView<float> Zs;
};

struct Vec3VectorView {
    ArrayView<float> Xs;
    ArrayView<float> Ys;
    ArrayView<float> Zs;

    Vec3VectorView(RawVector3Vector& vec) :
        Xs{vec.xs},
        Ys{vec.ys},
        Zs{vec.zs} {
    }
};

}  // namespace gs4
