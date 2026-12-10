// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "iree/compiler/Codegen/Dialect/GPU/IR/IREEGPUAttrs.h"
#include "llvm/ADT/StringRef.h"

namespace mlir::iree_compiler::IREE::GPU::UnrealShaderTargetUtils {

// Returns a TargetAttr to describe the details of the given |target|, which can
// be a product name like "rtx3090"/"mali-g710"/"adreno", a microarchitecture
// name like "ampere"/"valhall", or "apple" for Apple/Metal GPUs. Returns a null
// TargetAttr if the given |target| is not recognized.
TargetAttr getTargetDetails(llvm::StringRef target, MLIRContext *context);

} // namespace mlir::iree_compiler::IREE::GPU::UnrealShaderTargetUtils
