// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VariantManagerClipboard.h"



TArray<TStrongObjectPtr<UVariant>> FVariantManagerClipboard::StoredVariants = TArray<TStrongObjectPtr<UVariant>>();
TArray<TStrongObjectPtr<UVariantSet>> FVariantManagerClipboard::StoredVariantSets = TArray<TStrongObjectPtr<UVariantSet>>();
TArray<TStrongObjectPtr<UVariantObjectBinding>> FVariantManagerClipboard::StoredObjectBindings = TArray<TStrongObjectPtr<UVariantObjectBinding>>();
