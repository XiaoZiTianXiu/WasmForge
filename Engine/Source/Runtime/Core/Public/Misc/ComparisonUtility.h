// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "Containers/StringView.h"
#include "HAL/Platform.h"
#include "UObject/NameTypes.h"

namespace UE::ComparisonUtility {

/** Compare the two names, correctly ordering any numeric suffixes they may have */
CORE_API int32 CompareWithNumericSuffix(FName A, FName B);

/** Compare the two strings, correctly ordering any numeric suffixes they may have */
CORE_API int32 CompareWithNumericSuffix(FStringView A, FStringView B);

/** Compare the two strings, correctly ordering any numeric components they may have */
CORE_API int32 CompareNaturalOrder(FStringView A, FStringView B);

} // namespace UE::ComparisonUtility
