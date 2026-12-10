// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Presets/PropertyAnimatorCorePresetBase.h"

#include "Animators/PropertyAnimatorCoreBase.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Presets/PropertyAnimatorCoreJsonPresetArchive.h"
#include "Presets/PropertyAnimatorCorePresetable.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

FText UPropertyAnimatorCorePresetBase::GetPresetDisplayName() const
{
	return !PresetDisplayName.IsEmpty() ? PresetDisplayName : FText::FromString(FName::NameToDisplayString(PresetName.ToString(), /** IsBool */false));
}

void UPropertyAnimatorCorePresetBase::CreatePreset(FName InName, const TArray<IPropertyAnimatorCorePresetable*>& InPresetableItem)
{
	PresetName = InName;
}

TSharedRef<FPropertyAnimatorCorePresetArchiveImplementation> UPropertyAnimatorCorePresetBase::GetArchiveImplementation() const
{
	return FPropertyAnimatorCorePresetJsonArchiveImplementation::Get().ToSharedRef();
}
