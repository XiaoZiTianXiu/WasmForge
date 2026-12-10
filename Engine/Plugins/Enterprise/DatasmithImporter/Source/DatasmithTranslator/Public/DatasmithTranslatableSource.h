// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DatasmithSceneSource.h"

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

class IDatasmithScene;
class IDatasmithTranslator;

/**
 * Scopes a translator's loading lifecycle.
 */
class DATASMITHTRANSLATOR_API FDatasmithSceneGuard
{
public:
	FDatasmithSceneGuard(const TSharedPtr<IDatasmithTranslator>& Translator, const TSharedRef<IDatasmithScene>& Scene, bool& bOutLoadOk);

	~FDatasmithSceneGuard();

private:
	TSharedPtr<IDatasmithTranslator> Translator;
};

/**
 * Wrap a source with an adapted translator.
 * This scopes the lifecycle of a translator, 
 */
struct DATASMITHTRANSLATOR_API FDatasmithTranslatableSceneSource
{
	FDatasmithTranslatableSceneSource(const FDatasmithSceneSource& Source);
	~FDatasmithTranslatableSceneSource();

	bool IsTranslatable() const;

	bool Translate(TSharedRef<IDatasmithScene> Scene);

	TSharedPtr<IDatasmithTranslator> GetTranslator() const;

private:
	/** Translator currently in use (null when not importing) */
	TSharedPtr<IDatasmithTranslator> Translator;

	/** internal helper to release scene */
	TUniquePtr<FDatasmithSceneGuard> SceneGuard;
};