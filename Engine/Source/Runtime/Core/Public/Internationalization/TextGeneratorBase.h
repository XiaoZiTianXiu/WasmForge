// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "ITextGenerator.h"
#include "Serialization/StructuredArchive.h"
#include "UObject/NameTypes.h"

/**
 * Base class implementation for ITextGenerator.
 */
class FTextGeneratorBase : public ITextGenerator
{
public: // Serialization
	/**
	 * Gets the type ID of this generator. The type ID is used to reconstruct this type for serialization and must be registered with FText::RegisterTextGenerator().
	 */
	CORE_API virtual FName GetTypeID() const override;

	/**
	 * Serializes this generator.
	 */
	CORE_API virtual void Serialize(FStructuredArchive::FRecord Record) override;
};
