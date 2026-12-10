// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/CriticalSection.h"
#include "Internationalization/Text.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Misc/FrameNumber.h"
#include "Misc/OutputDevice.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

class AActor;
class FProperty;
class ISequencer;
class UAnimGenOfflineGeneratorSection;
class ULevelSequence;
class UMovieScene;
class UMovieSceneSection;
class UMovieSceneSequence;
class UObject;

#define UE_API ANIMGENOFFLINE_API

/** Building blocks for the AnimGenOffline scripting subsystem and the scripting subsystems of generator plugins. Game thread only.
 * A function that fails returns false or null and gives the reason in OutError, ready for RaiseScriptError. */
namespace UE::AnimGenOffline::Scripting
{
	/** Reports a failure as a Python exception or a tool error, or logs a script error when no script runs.
	 * Does not unwind, so return right afterwards. */
	UE_API void RaiseScriptError(const FString& Message);

	/** RaiseScriptError with the message prefixed by the script function name, as in "AddCharacter: the sequence is null". */
	UE_API void RaiseScriptError(const TCHAR* FunctionName, const FString& Message);

	/** While alive, RaiseScriptError with a function name reports this name instead, so a function that wraps another reports itself.
	 * The outermost scope wins. The name must outlive the scope, pass a literal. */
	class FScopedScriptFunctionName final
	{
	public:
		UE_API explicit FScopedScriptFunctionName(const TCHAR* InFunctionName);
		UE_API ~FScopedScriptFunctionName();

		FScopedScriptFunctionName(const FScopedScriptFunctionName&) = delete;
		FScopedScriptFunctionName& operator=(const FScopedScriptFunctionName&) = delete;

	private:
		bool bPushed = false;
	};

	/** The error of a function that needs a generated animation the section does not have. It names the call to make first. */
	UE_API FString MakeNoGeneratedAnimationError();

	/** The text a property marked PasswordField exports as when it holds a value. Importing this text keeps that value. */
	inline const TCHAR* const RedactedValueText = TEXT("<redacted>");

	/** Collects warnings and errors logged while it is alive, and the text of suppressed dialogs, so a script error can quote the reason.
	 * A full capture drops its oldest line. InCategory limits the log lines to one category, None takes all. */
	class FScopedLogCapture final : public FOutputDevice
	{
	public:
		UE_API explicit FScopedLogCapture(FName InCategory = NAME_None);
		UE_API virtual ~FScopedLogCapture() override;

		FScopedLogCapture(const FScopedLogCapture&) = delete;
		FScopedLogCapture& operator=(const FScopedLogCapture&) = delete;

		//~ Begin FOutputDevice overrides.
		UE_API virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override;

		/** The log serializes to the capture on the thread that logs instead of queueing for the log thread, so a line is there right after its call. */
		virtual bool CanBeUsedOnMultipleThreads() const override
		{
			return true;
		}
		//~ End FOutputDevice overrides.

		/** The captured lines joined into one sentence list, newest last, or empty text when nothing was captured. */
		UE_API FString GetSummary(int32 MaxNumLines = 4) const;

	private:
		// Guards Lines, which any thread that logs can add to while the game thread reads them.
		mutable FCriticalSection LinesLock;
		TArray<FString> Lines;
		FName Category;
	};

	/** The level sequence that owns Section, or null when Section is null or lives outside a level sequence. */
	UE_API ULevelSequence* FindLevelSequence(const UMovieSceneSection* Section);

	/** The movie scene that owns Section, or null. */
	UE_API UMovieScene* FindMovieScene(const UMovieSceneSection* Section);

	/** Checks that Section is a live Generated Animation section inside a level sequence. Call this first on a section argument. */
	UE_API bool ValidateGeneratorSection(const UAnimGenOfflineGeneratorSection* Section, FString& OutError);

	/** Makes Sequence the focused sequence of the level editor Sequencer, as a sub sequence of the open root where it is one.
	 * Refused while another sequence generates. Never opens a message box. Returns null with OutError set on failure. */
	UE_API TSharedPtr<ISequencer> OpenSequencer(ULevelSequence* Sequence, FString& OutError);

	/** Asks for the curve editor selection sync before a transaction that refreshes the Sequencer tree.
	 * Asked for inside it, Sequencer would keep that transaction open until the next tick. */
	UE_API void RequestSelectionSyncOutsideTransaction(ISequencer& Sequencer);

	/** ValidateGeneratorSection followed by OpenSequencer for the level sequence that owns Section. */
	UE_API TSharedPtr<ISequencer> OpenSequencerForSection(const UAnimGenOfflineGeneratorSection* Section, FString& OutError);

	/** Every Generated Animation section on the generator and mixer tracks of the bindings, ordered by track name number, which
	 * follows the order tracks were added within an editor session, and the sections of one track by start. */
	UE_API void FindGeneratorSections(const UMovieSceneSequence* Sequence, TArray<UAnimGenOfflineGeneratorSection*>& OutSections);

	/** Converts a display rate frame, as Sequencer shows it, to a tick of the movie scene.
	 * Fails for a null movie scene and for a frame outside the range the tick resolution can represent. */
	UE_API bool DisplayFrameToTick(const UMovieScene* MovieScene, int32 DisplayFrame, FFrameNumber& OutTick, FString& OutError);
	UE_API bool DisplayFrameToTick(const UMovieSceneSequence* Sequence, int32 DisplayFrame, FFrameNumber& OutTick, FString& OutError);
	UE_API bool DisplayFrameToTick(const UMovieSceneSection* Section, int32 DisplayFrame, FFrameNumber& OutTick, FString& OutError);

	/** DisplayFrameToTick for a list of frames. OutTicks is parallel to DisplayFrames. Stops at the first frame that fails. */
	UE_API bool DisplayFramesToTicks(const UMovieScene* MovieScene, TConstArrayView<int32> DisplayFrames, TArray<FFrameNumber>& OutTicks, FString& OutError);

	/** Converts a tick to the nearest display rate frame number. Returns zero when the movie scene is null. */
	UE_API int32 TickToDisplayFrame(const UMovieScene* MovieScene, FFrameNumber Tick);
	UE_API int32 TickToDisplayFrame(const UMovieSceneSequence* Sequence, FFrameNumber Tick);
	UE_API int32 TickToDisplayFrame(const UMovieSceneSection* Section, FFrameNumber Tick);

	/** The path name of Object, such as /Game/Folder/Asset.Asset, or an empty string for null. */
	UE_API FString GetObjectPathString(const UObject* Object);

	/** A JSON string holding the path name of Object, or JSON null for a null object. */
	UE_API TSharedRef<FJsonValue> MakeJsonObjectPath(const UObject* Object);

	/** The label of Actor, or the default label it would get when it has none. Unlike GetActorLabel it never stores a label, so reads change nothing. */
	UE_API FString GetActorLabelWithoutWriting(const AActor& Actor);

	/** {"x", "y", "z"} in Unreal units. */
	UE_API TSharedRef<FJsonObject> MakeJsonVector(const FVector& Vector);

	/** {"pitch", "yaw", "roll"} in degrees. */
	UE_API TSharedRef<FJsonObject> MakeJsonRotator(const FRotator& Rotator);

	/** {"location": vector, "rotation": rotator} plus "scale" when asked for. */
	UE_API TSharedRef<FJsonObject> MakeJsonTransform(const FTransform& Transform, bool bIncludeScale = false);

	UE_API TArray<TSharedPtr<FJsonValue>> MakeJsonIntArray(TConstArrayView<int32> Values);
	UE_API TArray<TSharedPtr<FJsonValue>> MakeJsonNameArray(TConstArrayView<FName> Names);
	UE_API TArray<TSharedPtr<FJsonValue>> MakeJsonStringArray(TConstArrayView<FString> Strings);

	/** The ticks converted to display rate frame numbers of the movie scene, in the given order. */
	UE_API TArray<TSharedPtr<FJsonValue>> MakeJsonFrameArray(const UMovieScene* MovieScene, TConstArrayView<FFrameNumber> Ticks);

	/** Writes start_frame, last_frame (the last frame in the range, which can be a fraction for generated animation),
	 * end_frame_exclusive (the first frame after the range) and end_frame, a copy of the exclusive end or else of last_frame. */
	UE_API void SetJsonFrameRange(FJsonObject& Json, double StartFrame, double LastFrame, double EndFrameExclusive, bool bEndFrameIsExclusive);

	/** Serializes a JSON object to compact text, which is what the script functions return. */
	UE_API FString JsonToString(const TSharedRef<FJsonObject>& Object);

	/** Parses text that must hold one JSON object. Returns null with OutError set when it does not. */
	UE_API TSharedPtr<FJsonObject> ParseJsonObject(const FString& JsonText, FString& OutError);

	/** Whether the reflection helpers offer a property: it has every flag in RequiredFlags, is not deprecated,
	 * and is not limited to class defaults when Object is an instance. */
	UE_API bool IsScriptableProperty(const FProperty* Property, const UObject* Object, EPropertyFlags RequiredFlags);

	/** Whether the EditCondition of a property passes on Object, as the details panel evaluates it, also one that calls
	 * a bool UFUNCTION without parameters. A property without a condition is editable. */
	UE_API bool IsPropertyEditable(const FProperty* Property, const UObject* Object);

	/** The value of a property as JSON: enums by name, structs as objects by C++ member name, object and class references as paths or null.
	 * A PasswordField property exports RedactedValueText, or empty text when it holds nothing. */
	UE_API TSharedPtr<FJsonValue> ExportPropertyToJson(const FProperty* Property, const UObject* Object);

	/** Describes a property for an agent: display_name, type, category, tooltip, editable, read_only, and where they apply
	 * edit_condition, enum_values, clamp_min, clamp_max, object_class and is_secret. */
	UE_API TSharedRef<FJsonObject> DescribePropertyToJson(const FProperty* Property, const UObject* Object);

	/** {"PropertyName": value} for every scriptable property of Object, by C++ name. The default exports what the details panel shows,
	 * CPF_Config exports the config properties of a settings object. */
	UE_API TSharedRef<FJsonObject> ExportPropertiesToJson(const UObject* Object, EPropertyFlags RequiredFlags = CPF_Edit);

	/** {"PropertyName": description} for the same properties, see DescribePropertyToJson. */
	UE_API TSharedRef<FJsonObject> DescribePropertiesToJson(const UObject* Object, EPropertyFlags RequiredFlags = CPF_Edit);

	/** A number of a JSON import that lay outside its ClampMin and ClampMax range: where it is, such as SpeedProfile.Speed or Points[2].X,
	 * the value the caller asked for and the value the property got. */
	struct FClampedPropertyValue
	{
		FString PropertyPath;
		double RequestedValue = 0.0;
		double AppliedValue = 0.0;
	};

	/** The clamped numbers as the JSON array a script result holds: property, requested and applied per number. */
	UE_API TArray<TSharedPtr<FJsonValue>> MakeClampedValuesJson(TConstArrayView<FClampedPropertyValue> ClampedValues);

	/** Checks, without changing Object, that Values ({"PropertyName": value}) can be imported: names, members, types, ranges, name
	 * lengths and object paths. OutChangedProperties receives the changes, OutClampedValues the numbers an import clamps. */
	UE_API bool ValidatePropertiesJson(const UObject* Object, const FJsonObject& Values, FString& OutError, EPropertyFlags RequiredFlags = CPF_Edit,
		TArray<FName>* OutChangedProperties = nullptr, TArray<FClampedPropertyValue>* OutClampedValues = nullptr);

	/** Imports {"PropertyName": value} onto Object like details panel edits: all or none, numbers clamped, edit conditions judged
	 * with every value applied. TransactionText makes one transaction. The out arrays get changes and clamped numbers. */
	UE_API bool ImportPropertiesFromJson(UObject* Object, const FJsonObject& Values, const FText& TransactionText, FString& OutError,
		EPropertyFlags RequiredFlags = CPF_Edit, TArray<FName>* OutChangedProperties = nullptr, TArray<FClampedPropertyValue>* OutClampedValues = nullptr);

	/** Saves the config of a settings object as the settings editor does, to the default config file for a DefaultConfig class.
	 * Fails when that file is read only, without checking it out. */
	UE_API bool SaveSettingsConfig(UObject* SettingsObject, FString& OutError);

	/** Whether SaveSettingsConfig can write the config file of a settings object. Check this before changing the settings. */
	UE_API bool IsSettingsConfigWritable(const UObject* SettingsObject, FString& OutError);

	/** Turns an asset path a script passes into the object path of an Anim Sequence export. Fails on an invalid path, on an asset
	 * of another class there, and with bMustBeSavable on a read only file or folder. bOutReplacesAsset tells if one exists. */
	UE_API bool ResolveAnimSequenceExportPath(const FString& AssetPath, bool bMustBeSavable, FString& OutObjectPath, FString& OutError,
		bool* bOutReplacesAsset = nullptr);

	/** While alive, section edits neither outdate the animation nor start a Live Updates generation. Declare it before the
	 * transaction of the edit. The editor keeps ignoring edits it detects itself for a few frames after the scope ends. */
	class FScopedAutoGenerateSuppression final
	{
	public:
		UE_API FScopedAutoGenerateSuppression();
		UE_API ~FScopedAutoGenerateSuppression();

		FScopedAutoGenerateSuppression(const FScopedAutoGenerateSuppression&) = delete;
		FScopedAutoGenerateSuppression& operator=(const FScopedAutoGenerateSuppression&) = delete;

	private:
		bool bPushed = false;
	};
}

#undef UE_API
