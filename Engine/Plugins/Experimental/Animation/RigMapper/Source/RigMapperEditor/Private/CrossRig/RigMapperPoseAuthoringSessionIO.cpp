// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperPoseAuthoringSessionIO.h"

#include "CrossRig/RigMapperPoseAuthoringTypes.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/Archive.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include <initializer_list>

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#elif PLATFORM_UNIX || PLATFORM_MAC
#include <cstdio>
#endif

namespace UE::RigMapper::PoseAuthoringIO::Private
{
	constexpr int32 MaxJsonBytes = 16 * 1024 * 1024;
	constexpr int32 MaxChannels = 50000;
	constexpr int32 MaxExamples = 10000;
	// MaxJsonBytes is the binding size limit. Every counted value serializes as at least
	// {"Name":"x","Value":0} (>= 20 bytes), so a session over MaxTotalValues can never fit in
	// MaxJsonBytes: this count only fails early, before the JSON DOM and string are built, and never
	// rejects a session the byte cap would accept. One session of N channels with E examples costs
	// ~4N + 4NE values (both sides' channels, neutrals, fitting snapshots and full replay poses), so
	// rigs with thousands of channels fit far fewer than MaxExamples.
	constexpr int32 MinSerializedBytesPerValue = 20;
	constexpr int32 MaxTotalValues = MaxJsonBytes / MinSerializedBytesPerValue;
	constexpr int32 MaxStringLength = 4096;
	constexpr int32 MaxJsonDepth = 32;

	/** One schema for both directions prevents validation and persistence from drifting apart. */
	class FSessionCodec
	{
	public:
		FSessionCodec(bool bInReading, FString& InError)
			: bReading(bInReading)
			, Error(InError)
		{
		}

		bool Session(const TSharedRef<FJsonObject>& Object, FRigMapperPoseAuthoringSession& Value)
		{
			// Writes the version the data still has: an unmigrated schema-1 session stays schema 1, so a
			// later load still migrates it instead of reading its empty post-process fields as "none".
			double Version = Value.LoadedSchemaVersion;
			FString GroupId = Value.GroupId.ToString(EGuidFormats::DigitsWithHyphens);
			// Schema 1 differs only in what an empty post-process field means; MigrateImplicitPostProcess upgrades it.
			if (!Number(Object, TEXT("SchemaVersion"), Version)
				|| (Version != FRigMapperPoseAuthoringSession::SchemaVersion && Version != 1.0))
			{
				return Fail(TEXT("Unsupported or missing SchemaVersion."));
			}
			Value.LoadedSchemaVersion = static_cast<int32>(Version);
			if (!String(Object, TEXT("GroupId"), GroupId)
				|| !FGuid::ParseExact(GroupId, EGuidFormats::DigitsWithHyphens, Value.GroupId) || !Value.GroupId.IsValid())
			{
				return Fail(TEXT("GroupId must be a valid, nonzero GUID."));
			}
			if (!String(Object, TEXT("DefinitionPath"), Value.DefinitionPath)
				|| !String(Object, TEXT("Label"), Value.Label) || !Nonempty(Value.Label)
				|| !Enum(Object, TEXT("Rule"), Value.Rule, { TEXT("Independent"), TEXT("CombinedExpression") }))
			{
				return false;
			}
			TSharedRef<FJsonObject> Source = MakeShared<FJsonObject>();
			TSharedRef<FJsonObject> Target = MakeShared<FJsonObject>();
			if (!Child(Object, TEXT("Source"), Source) || !Side(Source, Value.Source)
				|| !Child(Object, TEXT("Target"), Target) || !Side(Target, Value.Target))
			{
				return false;
			}
			FRigMapperNameSet Labels;
			if (!Array(Object, TEXT("Examples"), Value.Examples, MaxExamples,
				[this, &Labels](const TSharedRef<FJsonObject>& Entry, FRigMapperPosePair& Pair)
				{
					if (!String(Entry, TEXT("Label"), Pair.Label) || !Unique(Pair.Label, Labels)
						|| !Timestamp(Entry, Pair.CapturedAtUtc))
					{
						return false;
					}
					TSharedRef<FJsonObject> PairSource = MakeShared<FJsonObject>();
					TSharedRef<FJsonObject> Reference = MakeShared<FJsonObject>();
					return Child(Entry, TEXT("Source"), PairSource) && Snapshot(PairSource, Pair.Source)
						&& Child(Entry, TEXT("TargetReference"), Reference) && Snapshot(Reference, Pair.TargetReference);
				}))
			{
				return false;
			}
			// Older schema-one sessions contain fitting evidence without physical replay state.
			if (bReading && !Object->HasField(TEXT("ExampleReplays")))
			{
				Value.ExampleReplays.Reset();
				return true;
			}
			FRigMapperNameSet ReplayLabels;
			return Array(Object, TEXT("ExampleReplays"), Value.ExampleReplays, MaxExamples,
				[this, &Labels, &ReplayLabels](const TSharedRef<FJsonObject>& Entry, FRigMapperAuthoringExampleReplay& Replay)
				{
					if (!String(Entry, TEXT("Label"), Replay.Label) || !Unique(Replay.Label, ReplayLabels))
					{
						return false;
					}
					if (!Labels.Contains(Replay.Label))
					{
						return Fail(FString::Printf(TEXT("Replay label '%s' does not match an example."), *Replay.Label));
					}
					TSharedRef<FJsonObject> SourceSettings = MakeShared<FJsonObject>();
					TSharedRef<FJsonObject> TargetSettings = MakeShared<FJsonObject>();
					TSharedRef<FJsonObject> SourcePose = MakeShared<FJsonObject>();
					TSharedRef<FJsonObject> TargetPose = MakeShared<FJsonObject>();
					return Child(Entry, TEXT("SourceSettings"), SourceSettings) && RigSettings(SourceSettings, Replay.SourceSettings)
						&& Child(Entry, TEXT("TargetSettings"), TargetSettings) && RigSettings(TargetSettings, Replay.TargetSettings)
						&& Child(Entry, TEXT("SourcePose"), SourcePose) && Snapshot(SourcePose, Replay.SourcePose)
						&& Child(Entry, TEXT("TargetPose"), TargetPose) && Snapshot(TargetPose, Replay.TargetPose);
				});
		}

	private:
		bool Fail(const FString& Message)
		{
			if (Error.IsEmpty())
			{
				Error = Message;
			}
			return false;
		}

		bool Nonempty(const FString& Value)
		{
			return !Value.TrimStartAndEnd().IsEmpty() || Fail(TEXT("Names and labels must not be empty."));
		}

		bool Unique(const FString& Value, FRigMapperNameSet& Seen)
		{
			if (!Nonempty(Value))
			{
				return false;
			}
			if (Seen.Contains(Value))
			{
				return Fail(FString::Printf(TEXT("Duplicate name or label: '%s'."), *Value));
			}
			Seen.Add(Value);
			return true;
		}

		TSharedPtr<FJsonValue> Field(const TSharedRef<FJsonObject>& Object, const TCHAR* Key, EJson Type)
		{
			const TSharedPtr<FJsonValue>* Value = Object->Values.Find(Key);
			if (!Value || !Value->IsValid() || (*Value)->Type != Type)
			{
				Fail(FString::Printf(TEXT("Missing or incorrectly typed field '%s'."), Key));
				return nullptr;
			}
			return *Value;
		}

		bool String(const TSharedRef<FJsonObject>& Object, const TCHAR* Key, FString& Value)
		{
			if (bReading)
			{
				const TSharedPtr<FJsonValue> Json = Field(Object, Key, EJson::String);
				if (!Json)
				{
					return false;
				}
				Value = Json->AsString();
			}
			if (Value.Len() > MaxStringLength)
			{
				return Fail(FString::Printf(TEXT("Field '%s' exceeds the string limit."), Key));
			}
			for (TCHAR Character : Value)
			{
				if (Character == 0)
				{
					return Fail(FString::Printf(TEXT("Field '%s' contains a null character."), Key));
				}
			}
			if (!bReading)
			{
				Object->SetStringField(Key, Value);
			}
			return true;
		}

		bool Number(const TSharedRef<FJsonObject>& Object, const TCHAR* Key, double& Value)
		{
			if (bReading)
			{
				const TSharedPtr<FJsonValue> Json = Field(Object, Key, EJson::Number);
				if (!Json)
				{
					return false;
				}
				Value = Json->AsNumber();
			}
			if (!FMath::IsFinite(Value))
			{
				return Fail(FString::Printf(TEXT("Field '%s' must be finite."), Key));
			}
			if (!bReading)
			{
				Object->SetNumberField(Key, Value);
			}
			return true;
		}

		bool Boolean(const TSharedRef<FJsonObject>& Object, const TCHAR* Key, bool& Value)
		{
			if (bReading)
			{
				const TSharedPtr<FJsonValue> Json = Field(Object, Key, EJson::Boolean);
				if (!Json)
				{
					return false;
				}
				Value = Json->AsBool();
			}
			else
			{
				Object->SetBoolField(Key, Value);
			}
			return true;
		}

		template<typename EnumType>
		bool Enum(const TSharedRef<FJsonObject>& Object, const TCHAR* Key, EnumType& Value, std::initializer_list<const TCHAR*> Names)
		{
			FString Text;
			int32 Index = 0;
			for (const TCHAR* Name : Names)
			{
				if (Index++ == static_cast<int32>(Value))
				{
					Text = Name;
				}
			}
			if (!String(Object, Key, Text))
			{
				return false;
			}
			Index = 0;
			for (const TCHAR* Name : Names)
			{
				if (Text.Equals(Name, ESearchCase::CaseSensitive))
				{
					Value = static_cast<EnumType>(Index);
					return true;
				}
				++Index;
			}
			return Fail(FString::Printf(TEXT("Unknown enum value for '%s': '%s'."), Key, *Text));
		}

		bool Child(const TSharedRef<FJsonObject>& Object, const TCHAR* Key, TSharedRef<FJsonObject>& Value)
		{
			if (bReading)
			{
				const TSharedPtr<FJsonValue> Json = Field(Object, Key, EJson::Object);
				if (!Json || !Json->AsObject().IsValid())
				{
					return false;
				}
				Value = Json->AsObject().ToSharedRef();
			}
			else
			{
				Object->SetObjectField(Key, Value);
			}
			return true;
		}

		template<typename ElementType, typename CodecType>
		bool Array(const TSharedRef<FJsonObject>& Object, const TCHAR* Key, TArray<ElementType>& Values, int32 Limit, CodecType Codec)
		{
			TArray<TSharedPtr<FJsonValue>> JsonValues;
			if (bReading)
			{
				const TSharedPtr<FJsonValue> Json = Field(Object, Key, EJson::Array);
				if (!Json)
				{
					return false;
				}
				JsonValues = Json->AsArray();
			}
			const int32 Count = bReading ? JsonValues.Num() : Values.Num();
			TotalValues += Count;
			if (Count > Limit)
			{
				return Fail(FString::Printf(TEXT("Array '%s' exceeds its limit of %d entries."), Key, Limit));
			}
			if (TotalValues > MaxTotalValues)
			{
				// Every channel on both rigs is stored whether included or not, so excluding channels
				// does not help; only fewer examples or smaller rigs do.
				return Fail(bReading
					? TEXT("Session file exceeds the total value limit and cannot be loaded.")
					: TEXT("Session exceeds the total value limit. Remove examples or use rigs with fewer channels; "
						"excluding channels does not reduce the saved size."));
			}
			if (bReading)
			{
				Values.SetNum(Count);
			}
			else
			{
				JsonValues.Reserve(Count);
			}
			for (int32 Index = 0; Index < Count; ++Index)
			{
				TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
				if (bReading)
				{
					if (!JsonValues[Index].IsValid() || JsonValues[Index]->Type != EJson::Object)
					{
						return Fail(FString::Printf(TEXT("Array '%s' must contain objects."), Key));
					}
					Entry = JsonValues[Index]->AsObject().ToSharedRef();
				}
				if (!Codec(Entry, Values[Index]))
				{
					return false;
				}
				if (!bReading)
				{
					JsonValues.Add(MakeShared<FJsonValueObject>(Entry));
				}
			}
			if (!bReading)
			{
				Object->SetArrayField(Key, JsonValues);
			}
			return true;
		}

		bool Path(const TSharedRef<FJsonObject>& Object, const TCHAR* Key, FSoftObjectPath& Value)
		{
			FString Text = Value.ToString();
			if (!String(Object, Key, Text))
			{
				return false;
			}
			if (bReading)
			{
				Value = FSoftObjectPath(Text);
			}
			return Text.IsEmpty() || Value.IsValid() || Fail(FString::Printf(TEXT("Invalid asset path in '%s'."), Key));
		}

		bool Timestamp(const TSharedRef<FJsonObject>& Object, FDateTime& Value)
		{
			// Decimal ticks preserve 100ns precision; JSON doubles cannot represent modern UTC ticks exactly.
			FString Text = LexToString(Value.GetTicks());
			if (!String(Object, TEXT("CapturedAtUtc"), Text) || Text.IsEmpty() || Text.Len() > 19)
			{
				return Fail(TEXT("CapturedAtUtc must be a UTC tick string."));
			}
			int64 Ticks = 0;
			const int64 MaxTicks = FDateTime::MaxValue().GetTicks();
			for (TCHAR Character : Text)
			{
				if (Character < TEXT('0') || Character > TEXT('9') || Ticks > (MaxTicks - (Character - TEXT('0'))) / 10)
				{
					return Fail(TEXT("CapturedAtUtc is outside the valid UTC tick range."));
				}
				Ticks = Ticks * 10 + Character - TEXT('0');
			}
			Value = FDateTime(Ticks);
			return true;
		}

		bool Snapshot(const TSharedRef<FJsonObject>& Object, FRigMapperPoseSnapshot& Value)
		{
			if (!Enum(Object, TEXT("Provider"), Value.Provider, { TEXT("Curves"), TEXT("AnimFrame"), TEXT("ControlRigControls") })
				|| !Timestamp(Object, Value.CapturedAtUtc))
			{
				return false;
			}
			FRigMapperNameSet Names;
			return Array(Object, TEXT("Values"), Value.Values, MaxChannels,
				[this, &Names](const TSharedRef<FJsonObject>& Entry, FRigMapperPoseValue& PoseValue)
				{
					return String(Entry, TEXT("Name"), PoseValue.Name) && Unique(PoseValue.Name, Names)
						&& Number(Entry, TEXT("Value"), PoseValue.Value);
				});
		}

		bool RigSettings(const TSharedRef<FJsonObject>& Settings, FRigMapperAuthoringRigSettings& Rig)
		{
			if (!Path(Settings, TEXT("Mesh"), Rig.Mesh) || !Path(Settings, TEXT("ControlRig"), Rig.ControlRig)
				|| !Path(Settings, TEXT("PostProcessAnimBlueprint"), Rig.PostProcessAnimBlueprint)
				|| ((!bReading || Settings->HasField(TEXT("PoseAsset"))) && !Path(Settings, TEXT("PoseAsset"), Rig.PoseAsset))
				|| !Path(Settings, TEXT("Animation"), Rig.Animation)
				|| !Enum(Settings, TEXT("Provider"), Rig.Provider, { TEXT("RawCurves"), TEXT("ControlCurves"), TEXT("AnimationFrame") })
				|| !Number(Settings, TEXT("TimeSeconds"), Rig.TimeSeconds)
				|| !Boolean(Settings, TEXT("bFrozenFrame"), Rig.bFrozenFrame))
			{
				return false;
			}
			return Rig.TimeSeconds >= 0.0 || Fail(TEXT("TimeSeconds must not be negative."));
		}

		bool Side(const TSharedRef<FJsonObject>& Object, FRigMapperAuthoringSide& Value)
		{
			TSharedRef<FJsonObject> Settings = MakeShared<FJsonObject>();
			TSharedRef<FJsonObject> Neutral = MakeShared<FJsonObject>();
			if (!Child(Object, TEXT("Settings"), Settings) || !RigSettings(Settings, Value.Settings)
				|| !Child(Object, TEXT("Neutral"), Neutral) || !Snapshot(Neutral, Value.Neutral))
			{
				return false;
			}
			FRigMapperNameSet Names;
			return Array(Object, TEXT("Channels"), Value.Channels, MaxChannels,
				[this, &Names](const TSharedRef<FJsonObject>& Entry, FRigMapperAuthoringChannel& Channel)
				{
					if (!String(Entry, TEXT("Name"), Channel.Name) || !Unique(Channel.Name, Names)
						|| !String(Entry, TEXT("Origin"), Channel.Origin)
						|| !Number(Entry, TEXT("Value"), Channel.Value) || !Number(Entry, TEXT("NeutralValue"), Channel.NeutralValue)
						|| !Number(Entry, TEXT("MixerWeight"), Channel.MixerWeight)
						|| !Number(Entry, TEXT("SliderMin"), Channel.SliderMin) || !Number(Entry, TEXT("SliderMax"), Channel.SliderMax)
						|| !Boolean(Entry, TEXT("bIncluded"), Channel.bIncluded) || !Boolean(Entry, TEXT("bEditable"), Channel.bEditable))
					{
						return false;
					}
					return Channel.SliderMin <= Channel.SliderMax || Fail(TEXT("SliderMin must not exceed SliderMax."));
				});
		}

		bool bReading;
		FString& Error;
		int64 TotalValues = 0;
	};

	bool CheckJsonBounds(const FString& Json, FString& OutError)
	{
		if (Json.Len() > MaxJsonBytes || FTCHARToUTF8(*Json, Json.Len()).Length() > MaxJsonBytes)
		{
			OutError = TEXT("Session JSON exceeds the 16 MiB limit. Remove examples or use rigs with fewer channels.");
			return false;
		}
		// Reject excessive nesting before the DOM parser allocates or descends into untrusted data.
		int32 Depth = 0;
		bool bInString = false;
		bool bEscaped = false;
		for (TCHAR Character : Json)
		{
			if (bInString)
			{
				if (bEscaped)
				{
					bEscaped = false;
				}
				else if (Character == TEXT('\\'))
				{
					bEscaped = true;
				}
				else if (Character == TEXT('"'))
				{
					bInString = false;
				}
			}
			else if (Character == TEXT('"'))
			{
				bInString = true;
			}
			else if (Character == TEXT('{') || Character == TEXT('['))
			{
				if (++Depth > MaxJsonDepth)
				{
					OutError = TEXT("Session JSON exceeds the nesting limit.");
					return false;
				}
			}
			else if (Character == TEXT('}') || Character == TEXT(']'))
			{
				--Depth;
			}
		}
		return true;
	}
}

bool FRigMapperPoseAuthoringSessionIO::Serialize(const FRigMapperPoseAuthoringSession& InSession, FString& OutJson, FString& OutError)
{
	using namespace UE::RigMapper::PoseAuthoringIO::Private;
	OutError.Reset();
	FRigMapperPoseAuthoringSession Session = InSession;
	const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	FSessionCodec Codec(false, OutError);
	if (!Codec.Session(Object, Session))
	{
		return false;
	}
	FString Json;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
	if (!FJsonSerializer::Serialize(Object, Writer) || !CheckJsonBounds(Json, OutError))
	{
		if (OutError.IsEmpty())
		{
			OutError = TEXT("Could not serialize session JSON.");
		}
		return false;
	}
	OutJson = MoveTemp(Json);
	return true;
}

bool FRigMapperPoseAuthoringSessionIO::Deserialize(const FString& InJson, FRigMapperPoseAuthoringSession& OutSession, FString& OutError)
{
	using namespace UE::RigMapper::PoseAuthoringIO::Private;
	OutError.Reset();
	if (!CheckJsonBounds(InJson, OutError))
	{
		return false;
	}
	TSharedPtr<FJsonObject> Object;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(InJson);
	if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
	{
		OutError = FString::Printf(TEXT("Invalid session JSON: %s"), *Reader->GetErrorMessage());
		return false;
	}
	FRigMapperPoseAuthoringSession Session;
	FSessionCodec Codec(true, OutError);
	if (!Codec.Session(Object.ToSharedRef(), Session))
	{
		return false;
	}
	OutSession = MoveTemp(Session);
	return true;
}

bool FRigMapperPoseAuthoringSessionIO::Load(const FString& InFilename, FRigMapperPoseAuthoringSession& OutSession, FString& OutError)
{
	using namespace UE::RigMapper::PoseAuthoringIO::Private;
	OutError.Reset();
	TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*InFilename, FILEREAD_Silent));
	if (!Reader)
	{
		OutError = TEXT("Could not open the session file for reading.");
		return false;
	}
	const int64 Size = Reader->TotalSize();
	if (Size <= 0 || Size > MaxJsonBytes)
	{
		OutError = TEXT("Session file is empty or exceeds the 16 MiB limit.");
		return false;
	}
	TArray<uint8> Bytes;
	Bytes.SetNumUninitialized(static_cast<int32>(Size));
	Reader->Serialize(Bytes.GetData(), Size);
	const bool bReadSucceeded = !Reader->IsError();
	if (!Reader->Close() || !bReadSucceeded)
	{
		OutError = TEXT("Could not read the complete session file.");
		return false;
	}
	FString Json;
	FFileHelper::BufferToString(Json, Bytes.GetData(), Bytes.Num());
	return Deserialize(Json, OutSession, OutError);
}

bool FRigMapperPoseAuthoringSessionIO::Save(
	const FString& InFilename, const FRigMapperPoseAuthoringSession& InSession, FString& OutError)
{
	using namespace UE::RigMapper::PoseAuthoringIO::Private;
	OutError.Reset();
	if (InFilename.IsEmpty())
	{
		OutError = TEXT("Choose a session filename before saving.");
		return false;
	}
	IFileManager& Files = IFileManager::Get();
	const FString Filename = FPaths::ConvertRelativePathToFull(InFilename);
	if (!Files.DirectoryExists(*FPaths::GetPath(Filename)) || Files.IsReadOnly(*Filename) || Files.DirectoryExists(*Filename))
	{
		OutError = TEXT("The session destination is read-only, a directory, or has no existing parent directory.");
		return false;
	}
	FString Json;
	if (!Serialize(InSession, Json, OutError))
	{
		return false;
	}
	const FString Temporary = Filename + TEXT(".") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tmp");
	TUniquePtr<FArchive> Writer(Files.CreateFileWriter(*Temporary, FILEWRITE_NoReplaceExisting | FILEWRITE_Silent));
	if (!Writer)
	{
		OutError = TEXT("Could not create a temporary session file beside the destination.");
		return false;
	}
	const FTCHARToUTF8 Utf8(*Json, Json.Len());
	Writer->Serialize(const_cast<ANSICHAR*>(Utf8.Get()), Utf8.Length());
	const bool bWriteSucceeded = !Writer->IsError();
	const bool bCloseSucceeded = Writer->Close();
	Writer.Reset();
	if (!bWriteSucceeded || !bCloseSucceeded)
	{
		Files.Delete(*Temporary, false, false, true);
		OutError = TEXT("Could not write the complete temporary session file. The destination was not changed.");
		return false;
	}

	// IFileManager::Move(Replace=true) deletes the old destination before attempting the move.
	// Native same-directory replacement leaves the old file intact if the rename fails.
	bool bMoved = false;
	if (!Files.IsReadOnly(*Filename))
	{
#if PLATFORM_WINDOWS
		bMoved = !!::MoveFileExW(*Temporary, *Filename, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#elif PLATFORM_UNIX || PLATFORM_MAC
		bMoved = ::rename(TCHAR_TO_UTF8(*Temporary), TCHAR_TO_UTF8(*Filename)) == 0;
#else
		if (!Files.FileExists(*Filename))
		{
			bMoved = Files.Move(*Filename, *Temporary, false, false, false, true);
		}
#endif
	}
	if (!bMoved)
	{
		Files.Delete(*Temporary, false, false, true);
		OutError = TEXT("Could not atomically replace the session file. The existing destination was not changed.");
		return false;
	}
	return true;
}
