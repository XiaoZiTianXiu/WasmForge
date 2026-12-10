// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TangentFlatteningTweenProxy.h"
#include "TweenModel.h"
#include "TransactionalTweenModelProxy.h"

#include <type_traits>

namespace UE::TweeningUtilsEditor
{
/**
 * Extends TUnderlyingModel with commonly expected shared functionality:
 *	- Undo / redo
 *	- As the tween function squishes the keys vertically, user-specified tangents are flattened.
 *	- In the future this can be extended to remove vertically stacked keys (same keys per frame). For now, no implemented tween function stack keys.
 *
 * Construct like this:
 *  using FModel = TEditorTweenModel<FFooTweenModel> // FFooTweenModel should inherit from FTweenModel.
 *	const TSharedRef<FModel> TweenModel = MakeShared<FModel>(
 *		WeakCurveEditor,							// TTangentFlatteningTweenProxy arg
 *		Bar											// Any arguments that FFooTweenModel requires for construction
 *	);
 */
template<typename TUnderlyingModel> requires std::is_base_of_v<FTweenModel, TUnderlyingModel>
using TEditorTweenModel = TTransactionalTweenModelProxy<TTangentFlatteningTweenProxy<TUnderlyingModel>>;

/**
 * TEditorTweenModel without the tangent flattening, for tween functions that compute their own tangents.
 * Flattening squishes the tangents by how much the selection was squished vertically, which would undo them.
 */
template<typename TUnderlyingModel> requires std::is_base_of_v<FTweenModel, TUnderlyingModel>
using TEditorTweenModelNoTangentFlattening = TTransactionalTweenModelProxy<TUnderlyingModel>;
}
