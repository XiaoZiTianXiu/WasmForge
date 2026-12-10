// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NNERuntimeRDGUtilsModelBuilder.h"
#include "Templates/UniquePtr.h"

namespace UE::NNERuntimeRDGUtils::Private
{

TUniquePtr<IModelBuilder> CreateNNEModelBuilder();

} // UE::NNERuntimeRDGUtils::Private

