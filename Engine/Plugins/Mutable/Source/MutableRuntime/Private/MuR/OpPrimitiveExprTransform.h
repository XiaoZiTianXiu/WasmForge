// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Transform.h"
#include "MuR/PrimitiveExpr.h"

namespace UE::Mutable::Private
{

	enum class EPrimitiveTransformError
	{
		None,
		InvalidValues,
		NonUniformScale,
	};

	/** 
	 * Transforms InMatrix in to a sanitized FTransform3f so it is compatible with OpPrimitiveExprTransform.
	 * 
	 * If invalid numbers (inf or nan), OutTransform is set to the Identity. In case of non-uniform scale, 
	 * OutTransform is modified to have the maximum component as scale factor, preserving axis reflexions.
	 *
	 * Returns the error code indicating what problem was found.
	 */
	EPrimitiveTransformError OpPrimitiveExprTransformGetSanitizedTransform(const FMatrix44f& InMatrix, FTransform3f& OutTransform);

	/** Applies Transform to Expr. It assumes the Transform has been generated using OpPrimitiveExprTransformGetSanitizedTransform() */
	void OpPrimitiveExprTransform(TNotNull<FPrimitiveExpr*> Expr, const FTransform3f& Transform);
}
