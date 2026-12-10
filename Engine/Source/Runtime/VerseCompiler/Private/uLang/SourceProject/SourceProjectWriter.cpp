// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "uLang/SourceProject/SourceProjectWriter.h"
#include "Containers/Array.h"
#include "uLang/Common/Misc/EnumUtils.h"
#include "uLang/SourceProject/PackageRole.h"
#include "uLang/SourceProject/SourceFileProject.h"
#include "uLang/SourceProject/SourceProjectUtils.h"
#include "uLang/Common/Text/FilePathUtils.h"
#include "uLang/JSON/JSON.h"
#include "uLang/SourceProject/VerseScope.h"

namespace uLang
{
bool ToJSON(const SWorkspacePackageRef& Value, JSONValue* JSON, JSONMemoryPoolAllocator& Allocator)
{
    if (!JSON)
    {
        return false;
    }

    JSON->SetObject();

    return ToJSON(Value._Name, "name", JSON, Allocator)
        && ToJSON(Value._DirPath, "path", JSON, Allocator);
}

bool ToJSON(const SWorkspaceDesc& Value, JSONDocument* JSON)
{
    if (!JSON)
    {
        return false;
    }

    JSON->SetObject();
    auto& Allocator = JSON->GetAllocator();

    if (!ToJSON(Value._Folders, "folders", JSON, Allocator))
    {
        return false;
    }
    
    if (Value._AddSettingsFunc && !Value._AddSettingsFunc(JSON, Value._WorkspaceFilePath))
    {
        return false;
    }

    return true;
}

bool ToJSON(const CSourceModule& Value, JSONDocument* JSON)
{
    if (!JSON)
    {
        return false;
    }

    JSON->SetObject();

    return true;
}

bool ToJSON(const EVerseScope Scope, JSONValue* JSON, JSONMemoryPoolAllocator& Allocator)
{
    if (!JSON)
    {
        return false;
    }
    return ToJSON(CUTF8StringView(ToString(Scope)), JSON, Allocator);
}

bool ToJSON(const EPackageRole Role, JSONValue* JSON, JSONMemoryPoolAllocator& Allocator)
{
    if (!JSON)
    {
        return false;
    }
    return ToJSON(CUTF8StringView(ToString(Role)), JSON, Allocator);
}

bool ToJSON(const CSourcePackage::SSettings& Value, JSONValue* JSON, JSONMemoryPoolAllocator& Allocator)
{
    if (!JSON)
    {
        return false;
    }

    JSON->SetObject();

    return ToJSON(Value._VersePath, "versePath", JSON, Allocator)
        && ToJSON(Value._VerseScope, "verseScope", JSON, Allocator)
        && ToJSON(Value._Role, "role", JSON, Allocator)
        && ToJSON(Value._VerseVersion, "verseVersion", JSON, Allocator)
        && (!Value._bTreatModulesAsImplicit || ToJSON(Value._bTreatModulesAsImplicit, "treatModulesAsImplicit", JSON, Allocator))
        && ToJSON(Value._DependencyPackages, "dependencyPackages", JSON, Allocator)
        && ToJSON(Value._VniDestDir, "vniDestDir", JSON, Allocator)
        && ToJSON(Value._bAllowExperimental, "allowExperimental", JSON, Allocator)
        && ToJSON(Value._bEnableVNI, "enableVNI", JSON, Allocator);
}

bool ToJSON(const CSourcePackage& Value, JSONDocument* JSON)
{
    return ToJSON(Value.GetSettings(), JSON, JSON->GetAllocator());
}

bool ToJSON(const SPackageDesc& Value, JSONValue* JSON, JSONMemoryPoolAllocator& Allocator)
{
    if (!JSON)
    {
        return false;
    }

    JSON->SetObject();

    return ToJSON(Value._Name, "name", JSON, Allocator)
        && ToJSON(Value._PublicName, "publicName", JSON, Allocator)
        && ToJSON(Value._DirPath, "dirPath", JSON, Allocator)
        && ToJSON(Value._FilePaths, "filePaths", JSON, Allocator)
        && ToJSON(Value._Settings, "settings", JSON, Allocator);
}

bool ToJSON(const SPackageRef& Value, JSONValue* JSON, JSONMemoryPoolAllocator& Allocator)
{
    if (!JSON)
    {
        return false;
    }

    JSON->SetObject();

    return ToJSON(Value._FilePath, "path", JSON, Allocator)
        && ToJSON(Value._Desc, "desc", JSON, Allocator)
        && ToJSON(Value._ReadOnly, "readOnly", JSON, Allocator);
}

bool ToJSON(const SProjectDesc& Value, JSONDocument* JSON)
{
    if (!JSON)
    {
        return false;
    }

    JSON->SetObject();

    return ToJSON(Value._Packages, "packages", JSON, JSON->GetAllocator());
}

bool CSourceProjectWriter::WritePackage(const CSourcePackage& Package, const CUTF8String& DestinationDir, const EWriteFlags WriteFlags, SPackageDesc* OutPackageDesc) const
{
    auto WritePackageDesc = [&Package, &OutPackageDesc](const CUTF8StringView& NewPackageDir) {
        // Create package descriptor if requested
        if (OutPackageDesc)
        {
            OutPackageDesc->_DirPath = NewPackageDir;
            OutPackageDesc->_Name = Package.GetName();
            OutPackageDesc->_Settings = Package.GetSettings();
        }
    };

    // Reject packages with no name
    if (Package.GetName().IsEmpty())
    {
        _Diagnostics->AppendGlitch({
            EDiagnostic::ErrSyntax_MalformedPackageFile,
            CUTF8String("Package has no name.")
            });

        return false;
    }

    // Make flattened package name
    const CUTF8String FlatPackageName = Package.GetName().Replace('/', '-');

    // Build directory for new package
    const CUTF8String NewPackageDir = FilePathUtils::CombinePaths(DestinationDir, FlatPackageName);

    if (WriteFlags == EWriteFlags::UserSources &&
        Package.GetSettings()._VerseScope != Cases<EVerseScope::PublicUser, EVerseScope::InternalUser>)
    {
        WritePackageDesc(NewPackageDir);
        return true; // Continue iteration without writing out the snippets/digests for this package.
    }

    // Remove the package directory if it already exists
    if (_FileSystem->DoesDirectoryExist(NewPackageDir.AsCString()))
    {
        if (!_FileSystem->DeleteDirectory(NewPackageDir.AsCString()))
        {
            _Diagnostics->AppendGlitch({
                EDiagnostic::ErrSystem_CannotDeleteDirectory,
                CUTF8String("Failed to remove preexisting package directory `%s`.", *DestinationDir)
                });

            return false;
        }
    }

    // Recreate a new, empty directory
    if (!_FileSystem->CreateDirectory(NewPackageDir.AsCString()))
    {
        _Diagnostics->AppendGlitch({
            EDiagnostic::ErrSystem_CannotCreateDirectory,
            CUTF8String("Unable to create directory `%s`.", *NewPackageDir)
            });

        return false;
    }

    // Then loop over all modules
    auto WriteModule = [this, &WriteFlags](const CSourceModule& Module, const CUTF8String& ParentModuleDir, auto& WriteModule)
        {
            // Build directory for new module
            CUTF8String NewModuleDir = FilePathUtils::CombinePaths(ParentModuleDir, Module.GetName());
            if (!_FileSystem->CreateDirectory(NewModuleDir.AsCString()))
            {
                fprintf(stderr, "Failed to create module directory.\n");
                return false;
            }

            // Loop over all source snippets and place them into the module folder
            for (const TSRef<ISourceSnippet>& Snippet : Module._SourceSnippets)
            {
                if (!WriteSourceSnippet(Module, Snippet, NewModuleDir))
                {
                    return false;
                }
            }

            // Recurse into submodules
            for (const TSRef<CSourceModule>& Submodule : Module._Submodules)
            {
                if (!WriteModule(*Submodule, NewModuleDir, WriteModule))
                {
                    return false;
                }
            }

            // If we have a name override, we need to create a vmodule file in the directory so that 
            // subdirectories will also be renamed as they normally do.
            CUTF8StringView NameOverride = Module.GetNameFromFile();
            if (NameOverride.IsFilled() && CSourceFileProject::IsValidModuleName(NameOverride))
            {
                CUTF8String ModuleFile = FilePathUtils::CombinePaths(NewModuleDir, Module.GetName()) + ModuleExt;
                if (!_FileSystem->FileWrite(ModuleFile.AsCString(), "", 0))
                {
                    _Diagnostics->AppendGlitch({
                        EDiagnostic::ErrSystem_CannotWriteText,
                        CUTF8String("Unable to write module file `%s`.", *ModuleFile)
                        });
                }
            }

            return true;
        };
    if (!WriteModule(*Package._RootModule, NewPackageDir, WriteModule))
    {
        return false;
    }

    // Write digest if present and no source exists
    if (WriteFlags == EWriteFlags::All)
    {
        const bool bIsDigestPackage = Package._Digest.IsSet() && Package.GetNumSnippets() == 0;
        if (bIsDigestPackage)
        {
            // split on 'flat-package-name', and then append RHS of that to NewPackageDir
            if (!WriteDigestSnippet(Package._Digest->_Snippet, NewPackageDir, FlatPackageName))
            {
                return false;
            }
        }
    }

    WritePackageDesc(NewPackageDir);

    return true;
}

bool CSourceProjectWriter::WriteProject(const CSourceProject& Project, const CUTF8String& DestinationDir, CUTF8String* ResultProjectFilePath /*= nullptr*/, const EWriteFlags WriteFlags) const
{
    // Remove the destination directory if it already exists
    if (_FileSystem->DoesDirectoryExist(DestinationDir.AsCString()))
    {
        if (!_FileSystem->DeleteDirectory(DestinationDir.AsCString()))
        {
            _Diagnostics->AppendGlitch({
                EDiagnostic::ErrSystem_CannotDeleteDirectory,
                CUTF8String("Failed to remove preexisting destination directory `%s`.", *DestinationDir)
                });

            return false;
        }
    }

    // Create destination directory
    if (!_FileSystem->CreateDirectory(DestinationDir.AsCString()))
    {
        _Diagnostics->AppendGlitch({
            EDiagnostic::ErrSystem_CannotCreateDirectory,
            CUTF8String("Unable to create directory `%s`.", *DestinationDir)
            });

        return false;
    }

    // Loop over packages and write them out
    SProjectDesc ProjectDesc;
    ProjectDesc._Packages.Reserve(Project._Packages.Num());
    for (const CSourceProject::SPackage& Package : Project._Packages)
    {
        // Write each package
        SPackageDesc PackageDesc;
        if (!WritePackage(*Package._Package, DestinationDir, WriteFlags, &PackageDesc))
        {
            return false;
        }

        // Keep track in project descriptor
        ProjectDesc._Packages.Add({ 
            ._FilePath=EResult::Unspecified,
            ._Desc=PackageDesc,
            ._ReadOnly=Package._bReadonly,
            ._Build=true });
    }

    if (ResultProjectFilePath)
    {
        CUTF8String ProjectFilePath = FilePathUtils::CombinePaths(DestinationDir, CUTF8String("%s%s", *Project.GetName(), ProjectExt._Begin));
        WriteProjectFile(ProjectDesc, ProjectFilePath);
        *ResultProjectFilePath = ProjectFilePath;
    }

    return true;
}

bool CSourceProjectWriter::WriteProjectFile(const SProjectDesc& ProjectDesc, const CUTF8String& ProjectFilePath) const
{
    return WriteJSONFile(ProjectDesc, &ToJSON, EDiagnostic::ErrSyntax_MalformedProjectFile, ProjectFilePath);
}

bool CSourceProjectWriter::WriteVSCodeWorkspaceFile(const SWorkspaceDesc& WorkspaceDesc, const CUTF8String& WorkspaceFilePath) const
{
    return WriteJSONFile(WorkspaceDesc, &ToJSON, EDiagnostic::ErrSyntax_MalformedProjectFile, WorkspaceDesc._WorkspaceFilePath);
}

SProjectDesc CSourceProjectWriter::GetProjectDesc(const CSourceProject& Project)
{
    SProjectDesc ProjectDesc;

    for (const CSourceProject::SPackage& Package : Project._Packages)
    {
        SPackageRef PackageRef{};
        if (Package._Package->GetFilePath().IsFilled())
        {
            PackageRef._FilePath = Package._Package->GetFilePath();
        }
        else
        {
            PackageRef._Desc = SPackageDesc{ ._Name = Package._Package->GetName(), ._PublicName = Package._Package->GetPublicName(), ._DirPath = Package._Package->GetDirPath(), ._FilePaths = {}, ._Settings = Package._Package->GetSettings() };
        }
        PackageRef._ReadOnly = Package._bReadonly;
        ProjectDesc._Packages.Add(PackageRef);
    }

    return ProjectDesc;
}

CUTF8String MakeWorkspaceFolderDisplayName(const CUTF8StringView& VersePath, const CUTF8StringView& PublicName, const CUTF8StringView& Name)
{
    CUTF8StringBuilder Builder;
    if (!VersePath.IsEmpty())
    {
        Builder.Append(VersePath);
        Builder.Append(' ');
    }
    Builder.Append('(');
    Builder.Append(!PublicName.IsEmpty() ? PublicName : Name);
    Builder.Append(')');
    return Builder.MoveToString();
}

SWorkspaceDesc CSourceProjectWriter::GetWorkspaceDesc(const CSourceProject& Project, const CUTF8String& ProjectFilePath, const CUTF8String& DigestsDir, const ::TArray<CUTF8String> ProjectContentDirs)
{
    SWorkspaceDesc WorkspaceDesc;

    auto AddPackageFolder = [&WorkspaceDesc](const CSourceProject::SPackage& Package)
    {
        const CSourcePackage::SSettings& PackageSettings = Package._Package->GetSettings();
        if (PackageSettings._Role == ConstraintPackageRole)
        {
            return;
        }
        WorkspaceDesc._Folders.Add({._Name = MakeWorkspaceFolderDisplayName(
                                        PackageSettings._VersePath.ToStringView(),
                                        Package._Package->GetPublicName().ToStringView(),
                                        Package._Package->GetName().ToStringView()),
                                    ._DirPath = Package._Package->GetDirPath(),
                                    ._VersePath = PackageSettings._VersePath,
                                    ._bReadOnly = Package._bReadonly});
    };

    // The folders in VS Code and Verse Explorer will visually appear in the order which they are written to the workspace.
    // We want the "built-in Verse" library folders to appear after last, in a `Digests` top-level folder,
    // and for ProjectContentDirs to be sorted in order at the top
    TArray<int32_t> AddedIdxs;
    if (!ProjectContentDirs.IsEmpty())
    {
        for (const CUTF8String& ContentDir : ProjectContentDirs)
        {
            int32_t Idx = Project._Packages.IndexOfByPredicate([&](const CSourceProject::SPackage& Package) { 
                return Package._Package->GetDirPath() == ContentDir;
            });
            if (Idx != INDEX_NONE)
            {
                const CSourceProject::SPackage& ContentPackage = Project._Packages[AddedIdxs.Add_GetRef(Idx)];
                AddPackageFolder(ContentPackage);
                ++Idx;
                if (ULANG_ENSUREF(Project._Packages.Num() > Idx && ContentPackage._Package->GetSettings()._VersePath == Project._Packages[Idx]._Package->GetSettings()._VersePath,
                    "Expected /Asset dir with matching Verse path following /Content dir entry"))
                {
                    AddPackageFolder(Project._Packages[AddedIdxs.Add_GetRef(Idx)]);
                }
            }
        }
    }

    for (int32_t Idx = 0; Idx < Project._Packages.Num(); ++Idx)
    {
        if (!AddedIdxs.Contains(Idx))
        {
            AddPackageFolder(Project._Packages[Idx]);
        }
    }

    if (ULANG_ENSUREF(ProjectFilePath.IsFilled(), "An invalid project file path was passed when trying to create the workspace descriptor!"))
    {
        WorkspaceDesc._Folders.Add({
            ._Name="vproject (read-only)",
            ._DirPath=FilePathUtils::GetDirectory(ProjectFilePath)});
    }

    return WorkspaceDesc;
}

namespace Private
{
    // In order to preserve compilation order, we need to preseve any subdirectories in the module.
    CUTF8String GetSnippetRelativeDirectory(const CSourceModule& Module, const TSRef<ISourceSnippet>& Snippet)
    {
        const CUTF8String& ModulePath = Module.GetFilePath();
        if (ModulePath.IsFilled() && ModulePath != "/")
        {
            return FilePathUtils::ConvertFullPathToRelative(Snippet->GetPath(), FilePathUtils::GetDirectory(ModulePath));
        }
        else
        {
            return FilePathUtils::GetFileName(Snippet->GetPath());
        }
    }
}

bool CSourceProjectWriter::WriteSnippetInternal(const TSRef<ISourceSnippet>& Snippet, const CUTF8String& Path) const
{
    TOptional<CUTF8String> SnippetText = Snippet->GetText();
    if (SnippetText)
    {
        if (!_FileSystem->CreateDirectory(FilePathUtils::GetDirectory(Path).AsCString()) ||
            !_FileSystem->FileWrite(*Path, **SnippetText, (*SnippetText).ByteLen()))
        {
            _Diagnostics->AppendGlitch({
                EDiagnostic::ErrSystem_CannotWriteText,
                CUTF8String("Unable to write snippet file `%s`.", *Path)
                });

            return false;
        }
    }
    return true;
}

bool CSourceProjectWriter::WriteSourceSnippet(const CSourceModule& Module, const TSRef<ISourceSnippet>& Snippet, const CUTF8String& ContainingDir) const
{
    const CUTF8String NewSnippetPath = FilePathUtils::CombinePaths(ContainingDir, Private::GetSnippetRelativeDirectory(Module, Snippet));
    return WriteSnippetInternal(Snippet, NewSnippetPath);
}

/*
(FORT-819850) This was added as digests for cooked data from plugins, such as 'EntityFrameworkFortnite' or 'GameFeatures', would
be written out to the wrong location when using the 'WriteSourceSnippet' logic which assumes the target snippet/module
live under the same root path which is not true for cooked plugin data... ie the above examples would be written out to these locations:

(Dev build:) <root>\Saved\VerseProject\FortniteGame\CoronadoVerse-CoronadoVerse\CoronadoVerse.digest.verse (wrong!)
(Dev build:) <root>\CookedBuild\WindowsClient\Saved\VerseProject\FortniteGame\EntityFrameworkFortnite-BridgeComponent\BridgeComponent.digest.verse (wrong!)

So, instead we split the snippet at the 'flat-package-name' and append it to the target directory's path and get correct paths now:

(Dev build:) <root>\CookedBuild\WindowsClient\FortniteGame\Saved\VerseSnapshot\TestDigestLocation\CoronadoVerse-CoronadoVerse\CoronadoVerse.digest.verse"
(Dev build:) <root>\CookedBuild\WindowsClient\FortniteGame\Saved\VerseSnapshot\TestDigestLocation\EntityFrameworkFortnite-BridgeComponent\BridgeComponent.digest.verse

Note: Shipping builds were not affected by this as they do not snapshot the source digests
*/
bool CSourceProjectWriter::WriteDigestSnippet(const TSRef<ISourceSnippet>& Snippet, const CUTF8String& ContainingDir, const CUTF8String& FlatPackageName) const
{
    const CUTF8String SnippetPath = Snippet->GetPath();
    CUTF8StringView SnippetPathView = SnippetPath.ToStringView();
    int32_t Split = SnippetPathView.Find(FlatPackageName) + FlatPackageName.ByteLen();
    const CUTF8String NewSnippetPath = ContainingDir + SnippetPathView.SubViewTrimBegin(Split);

    return WriteSnippetInternal(Snippet, NewSnippetPath);
}

template<class T>
bool CSourceProjectWriter::WriteJSONFile(const T& Object, bool (*ToJSON)(const T& Value, JSONDocument* JSON), EDiagnostic SerializationError, const CUTF8String& DestinationPath) const
{
    // Set up RapidJSON memory management
    JSONAllocator Allocator;
    JSONMemoryPoolAllocator MemoryPoolAllocator(RAPIDJSON_ALLOCATOR_DEFAULT_CHUNK_CAPACITY, &Allocator);
    const size_t JSONStackCapacity = 1024;

    // Create document from object
    JSONDocument Document(&MemoryPoolAllocator, JSONStackCapacity, &Allocator);
    const bool bIsSerializeSuccess = ToJSON(Object, &Document);
    if (!bIsSerializeSuccess)
    {
        _Diagnostics->AppendGlitch({
            SerializationError,
            CUTF8String("Cannot serialize contents of file `%s`.", *DestinationPath)
            });

        return false;
    }

    // Serialize to a memory buffer
    JSONStringBuffer Buffer;
    JSONStringWriter Writer(Buffer);
    const bool bJSONWriteSuccess = Document.Accept(Writer);
    if (!bJSONWriteSuccess)
    {
        _Diagnostics->AppendGlitch({
            SerializationError,
            CUTF8String("Cannot serialize contents of file `%s`.", *DestinationPath)
            });

        return false;
    }

    // Write to file
    const bool bWriteSuccess = _FileSystem->FileWrite(DestinationPath.AsCString(), Buffer.GetString(), Buffer.GetSize());
    if (!bWriteSuccess)
    {
        _Diagnostics->AppendGlitch({
            EDiagnostic::ErrSystem_CannotWriteText,
            CUTF8String("Unable to write file `%s`.", *DestinationPath)
            });

        return false;
    }

    return true;
}

}
