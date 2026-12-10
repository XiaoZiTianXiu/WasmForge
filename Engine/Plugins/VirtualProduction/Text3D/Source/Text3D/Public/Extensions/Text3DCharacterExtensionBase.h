// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Text3DExtensionBase.h"
#include "Text3DTypes.h"
#include "Text3DCharacterExtensionBase.generated.h"

class UText3DCharacterBase;

/** Extension that handles character data for Text3D */
UCLASS(MinimalAPI, Abstract)
class UText3DCharacterExtensionBase : public UText3DExtensionBase
{
	GENERATED_BODY()

public:
	/** Get the amount of character */
	virtual uint16 GetCharacterCount() const
	{
		return 0;
	}

	/** Get per character data */
	virtual UText3DCharacterBase* GetCharacter(uint16 InCharacter) const
	{
		return nullptr;
	}

	/** Get all character data */
	virtual TConstArrayView<UText3DCharacterBase*> GetCharacters() const
	{
		return {};
	}

	/** Allocate visible characters to store data */
	virtual void AllocateCharacters(uint16 InCount) {}

#if WITH_EDITORONLY_DATA
	/** Used for detail customization within editor */
	UPROPERTY(EditInstanceOnly, Transient, Category="Character", meta=(TextCharacterSelector, AllowPrivateAccess=true))
	uint16 TextCharacterIndex = 0;
#endif
};