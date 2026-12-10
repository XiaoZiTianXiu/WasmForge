// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ChunkedArray.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Misc/TVariant.h"
#include "Serialization/StructuredArchiveFormatter.h"
#include "Serialization/Formatters/JsonArchiveOutputFormatter.h"

#include <string>

namespace CLI
{
	class App;
}

DECLARE_LOG_CATEGORY_EXTERN(LogUnrealPackageTool, Log, All);

namespace UE::PackageTool
{
// Parameters shared between multiple execution modes
struct FSharedParameters
{
	bool bJSON = false;

	FSharedParameters(CLI::App* InApp);
};

extern FSharedParameters* GShared;

// Base class for a subcommand which should be registered as part of UnrealPackageTool to add argument parsing to CLI::App
struct FSubcommand
{
	FSubcommand();
	virtual ~FSubcommand();
	UE_NONCOPYABLE(FSubcommand);

	virtual void RegisterSubcommand(FSharedParameters* InShared, CLI::App*) = 0;

	FSubcommand* Next = nullptr;
};


// Convert a utf8 command line parameter to an FString path, treating relative paths as relative to the working directory rather than the engine base dir
FString ConvertPathParameter(const std::string& InParam);

// Utility archive for printing json/package info to stdout
struct FArchiveStdOut : public FArchive
{
	int64 Pos = 0;

	~FArchiveStdOut();
	
	// Both formatter types provide utf8 text
	virtual void Serialize(void* Data, int64 Len) override;
	
	// Required for correct formatting of JSON output
	virtual int64 Tell() override;
};

// Structured archive formatter to print column-aligned human readable data.
// Allows us to share driving code with JSON output
// The output of this formatter is not indended for parsing/machine consumption
class FTextOutputFormatter final : public FStructuredArchiveFormatter
{
	static const constexpr int32 IndentWidth = 4;
	static const constexpr int32 MaxStringLength = 256;

	struct FStackEntry
	{
		int32 Indent = 0;
		int32 Alignment = 0;
	};

	FArchive& Ar;
	TArray<FStackEntry> Stack;
	// Buffer for converting to utf8 before outputting to underlying archive
	TUtf8StringBuilder<0> Buffer;
	
	int32 GetIndent() const;
	int32 GetAlignment() const;
	void MaybeFlushBuffer();
	void FlushBuffer();
	static bool LooksLikeBinary(FStringView View);
	static bool CharNeedsEscaping(TCHAR C);
	static bool NeedsEscaping(FStringView View);
	void WriteEscaped(FStringView View);

public:
	FTextOutputFormatter(FArchive& InAr);
	virtual ~FTextOutputFormatter();

	// Set the expected length of keys for the current record/map
	void SetAlignment(uint32 Alignment);

	//~ Begin FStructuredArchiveFormatter Interface
	virtual FArchive& GetUnderlyingArchive() override;
	virtual bool HasDocumentTree() const override;

	virtual void EnterRecord() override;
	virtual void LeaveRecord() override;
	virtual void EnterField(FArchiveFieldName Name) override;
	virtual void LeaveField() override;
	virtual bool TryEnterField(FArchiveFieldName Name, bool bEnterWhenSaving) override;
	virtual void EnterArray(int32& NumElements) override;
	virtual void LeaveArray() override;
	virtual void EnterArrayElement() override;
	virtual void LeaveArrayElement() override;
	virtual void EnterStream() override;
	virtual void LeaveStream() override;
	virtual void EnterStreamElement() override;
	virtual void LeaveStreamElement() override;
	virtual void EnterMap(int32& NumElements) override;
	virtual void LeaveMap() override;
	virtual void EnterMapElement(FString& Name) override;
	virtual void LeaveMapElement() override;
	virtual void EnterAttributedValue() override;
	virtual void EnterAttribute(FArchiveFieldName AttributeName) override;
	virtual void EnterAttributedValueValue() override;
	virtual void LeaveAttribute() override;
	virtual void LeaveAttributedValue() override;
	virtual bool TryEnterAttribute(FArchiveFieldName AttributeName, bool bEnterWhenSaving) override;
	virtual bool TryEnterAttributedValueValue() override;
	virtual void Serialize(uint8& Value) override;
	virtual void Serialize(uint16& Value) override;
	virtual void Serialize(uint32& Value) override;
	virtual void Serialize(uint64& Value) override;
	virtual void Serialize(int8& Value) override;
	virtual void Serialize(int16& Value) override;
	virtual void Serialize(int32& Value) override;
	virtual void Serialize(int64& Value) override;
	virtual void Serialize(float& Value) override;
	virtual void Serialize(double& Value) override;
	virtual void Serialize(bool& Value) override;
	virtual void Serialize(UTF32CHAR& Value) override;
	virtual void Serialize(FString& Value) override;
	virtual void Serialize(FName& Value) override;
	virtual void Serialize(UObject*& Value) override;
	virtual void Serialize(FText& Value) override;
	virtual void Serialize(FWeakObjectPtr& Value) override;
	virtual void Serialize(FSoftObjectPtr& Value) override;
	virtual void Serialize(FSoftObjectPath& Value) override;
	virtual void Serialize(FLazyObjectPtr& Value) override;
	virtual void Serialize(FObjectPtr& Value) override;
	virtual void Serialize(TArray<uint8>& Value) override;
	virtual void Serialize(void* Data, uint64 DataSize) override;
	//~ End FStructuredArchiveFormatter Interface
	
};

/** Helpers for structured and unstructured output from subcommands */
struct FOutput
{
	TUniquePtr<FArchive> Archive;

	FArchive* operator->()
	{
		return Archive.Get();
	}

	FArchive& operator*()
	{
		return *Archive.Get();
	}
};

struct FStructuredOutput
{
	using FFormatter = TVariant<FJsonArchiveOutputFormatter, FTextOutputFormatter>;
	FOutput UnstructuredOutput;
	TUniquePtr<FFormatter> Formatter;
	FStructuredArchive Writer;

	FStructuredOutput(FOutput InUnstructured);
	UE_NONCOPYABLE(FStructuredOutput);

	FStructuredArchive* operator->()
	{
		return &Writer;
	}

	FStructuredArchive& operator*()
	{
		return Writer;
	}

	// When using FTextOutputFormatter, sets the expected maximum length of keys for the current record/map for alignment
	void SetAlignment(uint32 InAlignment);

	static TUniquePtr<FFormatter> MakeFormatter(bool bJSON, FArchive& UnstructuredOutput);
private:
	FStructuredArchiveFormatter& GetFormatter();
};

// Helper to write a string as UTF8 to an archive
inline void WriteString(FStringView S, FArchive& Ar)
{
	auto Converted = StringCast<UTF8CHAR>(S.GetData(), S.Len());
	Ar.Serialize((void*)GetData(Converted), GetNum(Converted) * sizeof(UTF8CHAR));
}

// Helpers to create output objects. Throw CLI::Error on failure.

// Creates output for stdout
FOutput CreateUnstructuredOutput();
// Creates output in the destination file
FOutput CreateUnstructuredOutputFile(const TCHAR* OutputFilename);
// Opens a file called Filename in the destination directory for output
FOutput CreateUnstructuredOutputInDirectory(const TCHAR* OutputDirectory, FStringView Filename);

// Creates output for stdout
FStructuredOutput CreateStructuredOutput();
// Creates output in the destination file
FStructuredOutput CreateStructuredOutputFile(const TCHAR* OutputFilename);
// Opens a file called Filename in the destination directory for output
FStructuredOutput CreateStructuredOutputInDirectory(const TCHAR* OutputDirectory, FStringView Filename);

}