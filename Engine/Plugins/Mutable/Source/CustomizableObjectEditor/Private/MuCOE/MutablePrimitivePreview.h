// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Box.h"

namespace UE::Geometry { class FDynamicMesh3; }
namespace UE::Mutable::Private { struct FPrimitiveExpr; }


void BuildPrimitiveMesh(const UE::Mutable::Private::FPrimitiveExpr& Primitive, const FBox& UniverseBounds, UE::Geometry::FDynamicMesh3& OutMesh);
