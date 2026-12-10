// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "GlobalSandboxedEditingEditorSettings.generated.h"

/** Settings shared with all editor instances. */
UCLASS(Config=EditorSettings, DefaultConfig)
class UGlobalSandboxedEditingEditorSettings : public UObject
{
	GENERATED_BODY()
public:
	
	static UGlobalSandboxedEditingEditorSettings* Get() { return GetMutableDefault<UGlobalSandboxedEditingEditorSettings>(); }

	/** @return The default path that sandboxes are exported to. */
	const FString& GetDefaultExportDirectory() const { return DefaultExportDirectory; }
	/** @param InPath Path to directory or file. In case of file, the directory will be extracted and set. */
	void SetDefaultExportDirectory(const FString& InPath);
	
	/** @return The default path that sandboxes are imported from. */
	const FString& GetDefaultImportDirectory() const { return DefaultImportDirectory; }
	/** @param InPath Path to directory or file. In case of file, the directory will be extracted and set. */
	void SetDefaultImportDirectory(const FString& InPath);
	
private:
	
	/** Default directory to export to. */
	UPROPERTY(EditAnywhere, Config, Category = "General")
	FString DefaultExportDirectory;
	
	/** Default directory to import from. */
	UPROPERTY(EditAnywhere, Config, Category = "General")
	FString DefaultImportDirectory;
};