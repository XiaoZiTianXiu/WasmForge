// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

struct FKeyHandle;

namespace UE::CurveEditorTools
{
class FLatticeDeformer2D;
struct FLatticePointMetaData;
template<typename TPointMetaData> class TLatticeDeformer2D;

/** We never add any points to this deformer. It's just used to keep track of the control points & edges displayed in the view. */
using FGlobalLatticeDeformer2D = FLatticeDeformer2D;
using FPerCurveDeformer2D = TLatticeDeformer2D<FLatticePointMetaData>;
}
