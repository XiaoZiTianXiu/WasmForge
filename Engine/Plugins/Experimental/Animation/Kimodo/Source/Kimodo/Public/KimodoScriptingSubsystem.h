// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "EditorSubsystem.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"

#include "KimodoScriptingSubsystem.generated.h"

#define UE_API KIMODO_API

/**
 * Scripts what is specific to the Kimodo pose generator for Python and AI agents: the Kimodo settings and the Kimodo model.
 *
 * Canonical workflow: add a character and set generator properties with UAnimGenOfflineScriptingSubsystem (AddCharacter,
 * SetPoseGeneratorProperties, SetMovementSource) -> its SetAnimDescription for one text prompt or its SetAnimDescriptionKeys
 * to switch the prompt at frames -> its GetAnimDescription for the segments the model gets -> its GenerateAnimationsAsync.
 * GetSettings and SetSettings choose where the model and its text encoder run and when the model unloads. GetModelStatus
 * reports what the worker holds, LoadModel loads it without a generation, UnloadModel and ClearTextEncoderCache free memory and disk space.
 *
 * Results are compact JSON text with snake_case keys, settings are keyed by their C++ property name. Invalid input raises a
 * script error, so Python gets an exception and AI tools get an error result.
 * The model state comes from the worker, which reports each load and unload itself. It is never derived from memory numbers.
 *
 * Every function is both PythonCallable and an MCP tool (AICallable), registered with the toolset registry when it is loaded.
 */
UCLASS(MinimalAPI)
class UKimodoScriptingSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;

	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;

	/** Returns the Kimodo settings as JSON: settings by property name, hugging_face_token_set, the configured devices and precision, and info with display names.
	 * The token itself is never returned. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Kimodo")
	UE_API FString GetSettings();

	/** Sets Kimodo settings from JSON, saves and returns them with changed, clamped and effects. A refused call changes nothing.
	 * A placement or precision change stops all workers, a new idle timeout reaches an idle one now. The token is refused. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Kimodo")
	UE_API FString SetSettings(const FString& SettingsJson);

	/** Returns the model state as JSON: model_state (not_loaded, loading, loaded, not_reported), the loaded and configured devices and precision,
	 * and last_request, which says whether the text encoder ran or the prompt came from its cache. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Kimodo")
	UE_API FString GetModelStatus();

	/** Loads the model on the configured devices without a generation, after an access check, waiting up to TimeoutSeconds.
	 * Returns the model status like GetModelStatus plus load_finished and load_seconds. A failed load raises with its reason. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "Kimodo")
	UE_API FString LoadModel(float TimeoutSeconds = 120.0f);

	/** Unloads the Kimodo model by stopping every inference worker, also those of other pose generators, which cancels queued and running
	 * generations. Returns the model status plus workers_stopped. The next generation loads the model again. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "Kimodo")
	UE_API FString UnloadModel();

	/** Deletes the text encoder cache: the 4 bit encoder weights and the prompt encodings. A cache with files stops every worker first,
	 * which cancels all generations. Returns freed_bytes, deleted and the model status. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "Kimodo")
	UE_API FString ClearTextEncoderCache();

private:
	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
};

#undef UE_API
