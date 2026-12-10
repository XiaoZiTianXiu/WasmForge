// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// uLang Parser Public API

#pragma once

#include "uLang/Common/Algo/Cases.h"
#include "uLang/Common/Containers/SharedPointerArray.h"
#include "uLang/Common/Misc/Event.h"
#include "uLang/Diagnostics/Glitch.h"

namespace uLang
{
enum class EBuildPhase : uint8_t
{
    Parse,
    SemanticAnalysis,
    Localization,
    IrGeneration,
    CodeGen,
    Link,
};

enum class EBuildEvent
{
    PersistentWeakMapDefinition,
    EntitlementSubclassDefinition,
    FunctionDefinition,
    ClassDefinition,
    TopLevelDefinition,
    UseOfExperimentalDefinition,
    UseOfDeprecatedDefinition,
    UseOfDiscontinuedDefinition,
    MissingEntitlement,
    ExportedMetadata,
    PhaseStarted,
    PhaseCompleted,
};

struct SBuildEventInfo
{
    SBuildEventInfo(EBuildEvent Type, uint32_t Int32)
        : Type{Type}
        , Int32{Int32}
    {
    }

    SBuildEventInfo(EBuildEvent Type, CUTF8String String)
        : Type{Type}
        , String{Move(String)}
    {
    }

    SBuildEventInfo() = delete;

    SBuildEventInfo(const SBuildEventInfo&) = delete;

    SBuildEventInfo(SBuildEventInfo&&) = delete;

    SBuildEventInfo& operator=(const SBuildEventInfo&) = delete;

    SBuildEventInfo& operator=(SBuildEventInfo&&) = delete;

    ~SBuildEventInfo()
    {
        if (Type == Cases<EBuildEvent::UseOfExperimentalDefinition, EBuildEvent::UseOfDeprecatedDefinition, EBuildEvent::UseOfDiscontinuedDefinition, EBuildEvent::MissingEntitlement, EBuildEvent::ExportedMetadata>)
        {
            String.~CUTF8String();
        }
        else
        {
            Int32.~uint32_t();
        }
    }

    EBuildEvent Type;
    union
    {
        uint32_t Int32;
        CUTF8String String;
    };
};

/// A single piece of exported metadata from a Verse definition annotated with @export_metadata.
struct SExportedMetadata
{
    CUTF8String Category;
    CUTF8String Key;
    CUTF8String Value;
    CUTF8String SourceFilePath; // Filesystem path of the .verse file that *referenced* the annotated definition (not the file declaring it).

    bool operator==(const SExportedMetadata& Other) const
    {
        return Category == Other.Category && Key == Other.Key && Value == Other.Value && SourceFilePath == Other.SourceFilePath;
    }

    /// Serialize to a pipe-delimited string for real-time event broadcasting only.
    /// The build-event channel (SBuildEventInfo's tagged union) carries only uint32 or
    /// CUTF8String, so structured payloads must be encoded.  Fields are NOT escaped:
    /// the producer is expected to have rejected '|' inside any user-controlled field
    /// at semantic-analysis time (see ErrSemantic_ExportMetadataFieldContainsDelimiter).
    /// FromEventString is the canonical inverse and is the only supported decoder --
    /// persistent consumers should read SBuildStatistics::ExportedMetadata directly.
    CUTF8String ToEventString() const { return CUTF8String("%s|%s|%s|%s", Category.AsCString(), Key.AsCString(), Value.AsCString(), SourceFilePath.AsCString()); }

    /// Inverse of ToEventString.  Returns empty TOptional if the payload does not
    /// contain exactly three '|' separators (would indicate format drift between
    /// producer and consumer; if it ever fires in practice, treat as a bug).
    static TOptional<SExportedMetadata> FromEventString(const CUTF8StringView Payload)
    {
        const UTF8Char* const Data = Payload.Data();
        const int32_t Len = Payload.ByteLen();
        int32_t Sep[3];
        int32_t NumFound = 0;
        for (int32_t I = 0; I < Len; ++I)
        {
            if (Data[I] == '|')
            {
                if (NumFound >= 3)
                {
                    // Excess separator -- producer/consumer format drift.
                    return {};
                }
                Sep[NumFound++] = I;
            }
        }
        if (NumFound != 3)
        {
            return {};
        }
        SExportedMetadata Result;
        Result.Category       = CUTF8String(CUTF8StringView(Data,                Data + Sep[0]));
        Result.Key            = CUTF8String(CUTF8StringView(Data + Sep[0] + 1,   Data + Sep[1]));
        Result.Value          = CUTF8String(CUTF8StringView(Data + Sep[1] + 1,   Data + Sep[2]));
        Result.SourceFilePath = CUTF8String(CUTF8StringView(Data + Sep[2] + 1,   Data + Len));
        return Result;
    }
};

/// Various statistics for a given build that can be used in analytics.
struct SBuildStatistics
{
    uint32_t NumPersistentWeakMaps = 0;
    uint32_t NumEntitlementSubclasses = 0;
    uint32_t NumFunctions = 0;
    uint32_t NumClasses = 0;
    uint32_t NumTopLevelDefinitions = 0;
    TArray<CUTF8String> UsesOfExperimentalDefinitions;
    TArray<CUTF8String> UsesOfDeprecatedDefinitions;
    TArray<CUTF8String> UsesOfDiscontinuedDefinitions;
    TArray<CUTF8String> MissingEntitlements;
    TArray<SExportedMetadata> ExportedMetadata;
};

// Accumulated issues for full set of compilation passes
class CDiagnostics : public CSharedMix
{
public:

    // Just warnings (no info or errors)
    bool                            HasWarnings() const { return _Glitches.ContainsByPredicate([](const SGlitch* Glitch) -> bool { return Glitch->_Result.IsWarning(); }); }
    VERSECOMPILER_API int32_t                         GetWarningNum() const;

    // Just errors (no info or warnings)
    bool                            HasErrors() const { return _Glitches.ContainsByPredicate([](const SGlitch* Glitch) -> bool { return Glitch->_Result.IsError(); }); }
    VERSECOMPILER_API int32_t                         GetErrorNum() const;

    // Any type of glitch including info, warnings and errors
    bool                            HasGlitches() const { return _Glitches.IsFilled(); }
    int32_t                         GetGlitchNum() const { return _Glitches.Num(); }
    const TSRefArray<SGlitch>&      GetGlitches() const { return _Glitches; }
    bool                            IsGlitchWithId(uintptr_t VstIdentifier) const { return _Glitches.ContainsByPredicate([VstIdentifier](const SGlitch* Glitch) -> bool { return Glitch->_Locus._VstIdentifier == VstIdentifier; }); }

    bool HasUseOfExperimentalDefinition() const { return !_Statistics.UsesOfExperimentalDefinitions.IsEmpty(); }
    bool HasUseOfDeprecatedDefinition() const { return !_Statistics.UsesOfDeprecatedDefinitions.IsEmpty(); }
    bool HasUseOfDiscontinuedDefinition() const { return !_Statistics.UsesOfDiscontinuedDefinitions.IsEmpty(); }
    const SBuildStatistics& GetStatistics() const
    {
        return _Statistics;
    }

    void Reset()
    {
        _Glitches.Empty();
    }

    void AppendGlitch(const TSRef<SGlitch>& Glitch)
    {
        _Glitches.Add(Glitch);
        _OnGlitchEvent.Broadcast(Glitch);
    }

    void AppendGlitch(const TSPtr<SGlitch>& Glitch)
    {
        AppendGlitch(Glitch.AsRef());
    }

    void AppendGlitch(SGlitchResult&& Result, SGlitchLocus&& Locus)
    {
        AppendGlitch(TSRef<SGlitch>::New(Move(Result), Move(Locus)));
    }

    void AppendGlitch(SGlitchResult&& Result)
    {
        AppendGlitch(TSRef<SGlitch>::New(Move(Result), SGlitchLocus()));
    }

    void AppendGlitches(TSRefArray<SGlitch>& Glitches)
    {
        for (const TSRef<SGlitch>& NewGlitch : Glitches)
        {
            _OnGlitchEvent.Broadcast(NewGlitch);
        }
        _Glitches.Append(Glitches);
    }

    void Append(CDiagnostics&& Other)
    {
        for (const TSRef<SGlitch>& NewGlitch : Other._Glitches)
        {
            _OnGlitchEvent.Broadcast(NewGlitch);
        }
        _Glitches.Append(Move(Other._Glitches));

        for (uint32_t I = Other._Statistics.NumPersistentWeakMaps; I != 0; --I)
        {
            _OnBuildStatisticEvent.Broadcast({EBuildEvent::PersistentWeakMapDefinition, 1});
        }
        _Statistics.NumPersistentWeakMaps += Other._Statistics.NumPersistentWeakMaps;

        _OnBuildStatisticEvent.Broadcast({EBuildEvent::EntitlementSubclassDefinition, Other._Statistics.NumEntitlementSubclasses});
        _Statistics.NumEntitlementSubclasses += Other._Statistics.NumEntitlementSubclasses;

        _Statistics.NumClasses += Other._Statistics.NumClasses;

        _Statistics.NumFunctions += Other._Statistics.NumFunctions;

        _Statistics.NumTopLevelDefinitions += Other._Statistics.NumTopLevelDefinitions;

        for (CUTF8String UseOfExperimentalDefinition : Other._Statistics.UsesOfExperimentalDefinitions)
        {
            _OnBuildStatisticEvent.Broadcast({EBuildEvent::UseOfExperimentalDefinition, Move(UseOfExperimentalDefinition)});
        }
        _Statistics.UsesOfExperimentalDefinitions.Append(Other._Statistics.UsesOfExperimentalDefinitions);

        for (CUTF8String UseOfDeprecatedDefinition : Other._Statistics.UsesOfDeprecatedDefinitions)
        {
            _OnBuildStatisticEvent.Broadcast({EBuildEvent::UseOfDeprecatedDefinition, Move(UseOfDeprecatedDefinition)});
        }
        _Statistics.UsesOfDeprecatedDefinitions.Append(Other._Statistics.UsesOfDeprecatedDefinitions);

        for (CUTF8String UseOfDiscontinuedDefinition : Other._Statistics.UsesOfDiscontinuedDefinitions)
        {
            _OnBuildStatisticEvent.Broadcast({EBuildEvent::UseOfDiscontinuedDefinition, Move(UseOfDiscontinuedDefinition)});
        }
        _Statistics.UsesOfDiscontinuedDefinitions.Append(Other._Statistics.UsesOfDiscontinuedDefinitions);

        for (const CUTF8String& MissingEntitlement : Other._Statistics.MissingEntitlements)
        {
            _OnBuildStatisticEvent.Broadcast({EBuildEvent::MissingEntitlement, MissingEntitlement});
        }
        _Statistics.MissingEntitlements.Append(Other._Statistics.MissingEntitlements);

        for (const SExportedMetadata& Entry : Other._Statistics.ExportedMetadata)
        {
            if (!_Statistics.ExportedMetadata.ContainsByPredicate([&Entry](const SExportedMetadata& Existing) { return Existing == Entry; }))
            {
                _OnBuildStatisticEvent.Broadcast({EBuildEvent::ExportedMetadata, Entry.ToEventString()});
                _Statistics.ExportedMetadata.Emplace(Entry);
            }
        }
    }

    void AppendPersistentWeakMap()
    {
        ++_Statistics.NumPersistentWeakMaps;
        _OnBuildStatisticEvent.Broadcast({EBuildEvent::PersistentWeakMapDefinition, 1});
    }

    void AppendEntitlementSubclasses(uint32_t Count)
    {
        _Statistics.NumEntitlementSubclasses += Count;
        _OnBuildStatisticEvent.Broadcast({EBuildEvent::EntitlementSubclassDefinition, Count});
    }

    void AppendFunctionDefinition(const uint32_t Count)
    {
        _Statistics.NumFunctions += Count;
        _OnBuildStatisticEvent.Broadcast({EBuildEvent::FunctionDefinition, 1});
    }

    void AppendClassDefinition(const uint32_t Count)
    {
        _Statistics.NumClasses += Count;
        _OnBuildStatisticEvent.Broadcast({EBuildEvent::ClassDefinition, 1});
    }

    void AppendTopLevelDefinition(const uint32_t Count)
    {
        _Statistics.NumTopLevelDefinitions += Count;
        _OnBuildStatisticEvent.Broadcast({EBuildEvent::TopLevelDefinition, 1});
    }

    void AppendUseOfExperimentalDefinition(CUTF8String UseOfExperimentalDefinition)
    {
        _Statistics.UsesOfExperimentalDefinitions.Emplace(UseOfExperimentalDefinition);
        _OnBuildStatisticEvent.Broadcast({EBuildEvent::UseOfExperimentalDefinition, Move(UseOfExperimentalDefinition)});
    }

    void AppendUseOfDeprecatedDefinition(CUTF8String UseOfDeprecatedDefinition)
    {
        _Statistics.UsesOfDeprecatedDefinitions.Emplace(UseOfDeprecatedDefinition);
        _OnBuildStatisticEvent.Broadcast({EBuildEvent::UseOfDeprecatedDefinition, Move(UseOfDeprecatedDefinition)});
    }

    void AppendUseOfDiscontinuedDefinition(CUTF8String UseOfDiscontinuedDefinition)
    {
        _Statistics.UsesOfDiscontinuedDefinitions.Emplace(UseOfDiscontinuedDefinition);
        _OnBuildStatisticEvent.Broadcast({EBuildEvent::UseOfDiscontinuedDefinition, Move(UseOfDiscontinuedDefinition)});
    }

    void AppendMissingEntitlement(CUTF8String MissingEntitlement)
    {
        _Statistics.MissingEntitlements.Emplace(MissingEntitlement);
        _OnBuildStatisticEvent.Broadcast({EBuildEvent::MissingEntitlement, Move(MissingEntitlement)});
    }

    void AppendExportedMetadata(CUTF8String Category, CUTF8String Key, CUTF8String Value, CUTF8String SourceFilePath)
    {
        SExportedMetadata Entry{Move(Category), Move(Key), Move(Value), Move(SourceFilePath)};
        if (!_Statistics.ExportedMetadata.ContainsByPredicate([&Entry](const SExportedMetadata& Existing) { return Existing == Entry; }))
        {
            _OnBuildStatisticEvent.Broadcast({EBuildEvent::ExportedMetadata, Entry.ToEventString()});
            _Statistics.ExportedMetadata.Emplace(Move(Entry));
        }
    }

    void BeginPhase(EBuildPhase Phase)
    {
        _OnBuildStatisticEvent.Broadcast({EBuildEvent::PhaseStarted, static_cast<uint32_t>(Phase)});
    }

    void EndPhase(EBuildPhase Phase)
    {
        _OnBuildStatisticEvent.Broadcast({EBuildEvent::PhaseCompleted, static_cast<uint32_t>(Phase)});
    }

    using COnGlitchEvent = TEvent<const TSRef<SGlitch>&>;
    COnGlitchEvent::Registrar& OnGlitchEvent() { return _OnGlitchEvent; }

    using COnBuildStatisticEvent = TEvent<const SBuildEventInfo&>;
    COnBuildStatisticEvent::Registrar& OnBuildStatisticEvent() { return _OnBuildStatisticEvent; }

protected:
    // All the issues encountered across all the phases (Parser and SemanticAnalyzer)
    TSRefArray<SGlitch> _Glitches;
 
    SBuildStatistics _Statistics;

    COnGlitchEvent _OnGlitchEvent;
    COnBuildStatisticEvent _OnBuildStatisticEvent;
};
}
