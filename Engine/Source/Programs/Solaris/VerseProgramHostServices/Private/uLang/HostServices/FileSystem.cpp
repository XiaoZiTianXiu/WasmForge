// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "uLang/HostServices/FileSystem.h"
#include "uLang/Common/Text/UTF8StringBuilder.h"
#include "uLang/Common/Text/StringUtils.h"
#include "uLang/Common/Containers/Array.h"
#include "uLang/Common/Text/FilePathUtils.h"

#if ULANG_PLATFORM_WINDOWS
ULANG_THIRD_PARTY_INCLUDES_START
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#undef DeleteFile
#undef CreateDirectory
#undef LoadLibrary
#undef CopyFile
ULANG_THIRD_PARTY_INCLUDES_END
#elif ULANG_PLATFORM_LINUX
#include <sys/sendfile.h>
#elif ULANG_PLATFORM_MAC
#include "Mac/MacSystemIncludes.h"
#import <Foundation/Foundation.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/uio.h>
#endif
#if ULANG_PLATFORM_POSIX
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include <cstdio>

namespace uLang
{

namespace
{

// char version of the visitor
bool Visit(const char* FileName, const char* DirPath, bool bIsDirectory, const IFileSystem::CFileDirectoryVisitor& Visitor)
{
    return Visitor(FileName, DirPath, bIsDirectory);
};

} // anonymous namespace

bool CFileSystem::IterateDirectory(const char* Directory, bool bRecursive, const CFileDirectoryVisitor& Visitor, bool bIsVisitorThreadSafe)
{
#if ULANG_PLATFORM_WINDOWS
    bool Result = false;
    WIN32_FIND_DATAA Data = {};
    CUTF8StringBuilder SearchWildcard(Directory);
    SearchWildcard.Append('/');
    SearchWildcard.Append("*.*");

    const HANDLE Handle = FindFirstFileA(SearchWildcard.AsCString(), &Data);
    if (Handle != INVALID_HANDLE_VALUE)
    {
        Result = true;
        do
        {
            if (strcmp(Data.cFileName, ".") && strcmp(Data.cFileName, ".."))
            {
                const bool bIsDirectory = !!(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
                Result = Visit(Data.cFileName, Directory, bIsDirectory, Visitor);
                if (bRecursive && bIsDirectory)
                {
                    IterateDirectory(*FilePathUtils::CombinePaths(Directory, Data.cFileName), true, Visitor);
                }
            }
        } while (Result && FindNextFileA(Handle, &Data));
        FindClose(Handle);
    }
    return Result;
#elif ULANG_PLATFORM_POSIX
    bool Result = false;
    DIR* Handle = opendir(Directory);
    if (Handle)
    {
        Result = true;
        struct dirent* Entry = nullptr;
        while ((Entry = readdir(Handle)) != NULL)
        {
            if (strcmp(Entry->d_name, ".") && strcmp(Entry->d_name, ".."))
            {
                const bool bIsDirectory = Entry->d_type == DT_DIR;
                Result = Visit(Entry->d_name, Directory, bIsDirectory, Visitor);
                if (bRecursive && bIsDirectory)
                {
                    IterateDirectory(*FilePathUtils::CombinePaths(Directory, Entry->d_name), true, Visitor);
                }
            }
        }
        closedir(Handle);
    }
    return Result;
#endif 
}

bool CFileSystem::FileRead(const char* FilePath, const CFileMemAllocator& Allocator)
{
    // Disable MSVC warnings about fopen being unsafe.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4996)
#endif
    FILE* const File = fopen(FilePath, "rb");
#ifdef _MSC_VER
#pragma warning(pop)
#endif

    if (!File)
    {
        return false;
    }

    fseek(File, 0, SEEK_END);
    const long FileSize = ftell(File);

    if (FileSize)
    {
        void* const Memory = Allocator(static_cast<size_t>(FileSize));
        fseek(File, 0, SEEK_SET);
        fread(Memory, 1, FileSize, File);
    }

    fclose(File);
    return true;
}

bool CFileSystem::FileWrite(const char* FilePath, const char* Output, const size_t ByteSize, const EWriteFlags WriteFlags)
{
#if ULANG_PLATFORM_WINDOWS
    bool bIsFileReadOnly = false;
    DWORD OriginalFileAttributes = FILE_ATTRIBUTE_NORMAL;
    if (WriteFlags & EWriteFlags::EvenIfReadOnly)
    {
        OriginalFileAttributes = ::GetFileAttributesA(FilePath);
        if ((OriginalFileAttributes != INVALID_FILE_ATTRIBUTES) && (OriginalFileAttributes & FILE_ATTRIBUTE_READONLY))
        {
            bIsFileReadOnly = true;
            ::SetFileAttributesA(FilePath, OriginalFileAttributes &= ~(FILE_ATTRIBUTE_READONLY));
        }
    }

    HANDLE hFile = ::CreateFileA(FilePath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    const BOOL bWriteSuccess = ::WriteFile(hFile, Output, static_cast<DWORD>(ByteSize), NULL, NULL);
    if (bIsFileReadOnly)
    {
        ::SetFileAttributesA(FilePath, OriginalFileAttributes);
    }
    ::CloseHandle(hFile);
    return bWriteSuccess;

// TODO: (yiliang.siew) `NSFileManager`-specific implementation.

#elif ULANG_PLATFORM_POSIX
    const bool bIsFileReadOnly = ((access(FilePath, W_OK) == -1) && (errno = EACCES));
    struct stat FileAttributes = {};
    if (bIsFileReadOnly)
    {
        const int StatResult = stat(FilePath, &FileAttributes);
        if (StatResult == 0)
        {
            // Owner has write permission
            const int PermissionsChange = chmod(FilePath, FileAttributes.st_mode | S_IWUSR);
            if (PermissionsChange != 0)
            {
                return false;
            }
        }
    }
    FILE* FileHandle = fopen(FilePath, "w");
    if (FileHandle == NULL)
    {
        if (bIsFileReadOnly)
        {
            chmod(FilePath, FileAttributes.st_mode & ~(S_IWUSR));
        }
        return false;
    }
    const size_t BytesWritten = fwrite(Output, 1, ByteSize, FileHandle);
    fclose(FileHandle);
    return BytesWritten == ByteSize;

#else
    static_assert(false, "Unsupported platform for compilation!");
#endif
}

bool CFileSystem::DeleteFile(const char* FilePath)
{
#if ULANG_PLATFORM_WINDOWS
    return !!DeleteFileA(FilePath);
#elif ULANG_PLATFORM_POSIX
    return unlink(FilePath) == 0;
#endif
}

bool CFileSystem::DoesFileExist(const char* FilePath)
{
#if ULANG_PLATFORM_WINDOWS
    WIN32_FILE_ATTRIBUTE_DATA Info = {};
    return !!GetFileAttributesExA(FilePath, GetFileExInfoStandard, &Info);
#elif ULANG_PLATFORM_POSIX
    struct stat Info = {};
    return stat(FilePath, &Info) == 0;
#endif
}

bool CFileSystem::GetFilenameOnDisk(const char* FilePath, CUTF8String& OutFilenameOnDisk)
{
#if ULANG_PLATFORM_WINDOWS
    HANDLE hFile = CreateFileA(FilePath, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    // If the file exists on disk, read the capitalization from the path on disk, otherwise just return the (normalized) input filename
    if (hFile == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    TArray<char> CharArray(MAX_PATH);
    const uint32_t Length = GetFinalPathNameByHandleA(hFile, CharArray.GetData(), MAX_PATH, FILE_NAME_NORMALIZED);
    if (Length == 0)
    {
        OutFilenameOnDisk = FilePath;
    }
    else
    {
        OutFilenameOnDisk = CUTF8StringView(CharArray.GetData(), Length);
    }

    if (!CloseHandle(hFile))
    {
        return false;
    }

#elif ULANG_PLATFORM_POSIX
    // Assume POSIX filenames are case sensitive, though they're not.
    OutFilenameOnDisk = FilePath;
    if (!DoesFileExist(FilePath))
    {
        return false;
    }
#endif

    // Strip out everything after the last \ or /.
    for (int32_t CharIndex = OutFilenameOnDisk.ByteLen() - 1; CharIndex >= 0; --CharIndex)
    {
        const char Char = OutFilenameOnDisk[CharIndex];
        if (Char == '\\' || Char == '/')
        {
            OutFilenameOnDisk = OutFilenameOnDisk.ToStringView().SubViewTrimBegin(CharIndex + 1);
            break;
        }
    }

    return true;
}

bool CFileSystem::IsFileNewer(const char* FilePath, const char* ComparisonPath)
{
#if ULANG_PLATFORM_WINDOWS
    WIN32_FILE_ATTRIBUTE_DATA InfoLhs = {};
    const bool bLhsExists = !!GetFileAttributesExA(FilePath, GetFileExInfoStandard, &InfoLhs);

    WIN32_FILE_ATTRIBUTE_DATA InfoRhs = {};
    const bool bRhsExists = !!GetFileAttributesExA(ComparisonPath, GetFileExInfoStandard, &InfoRhs);
    
    ULARGE_INTEGER LhsTime;
    LhsTime.LowPart = InfoLhs.ftLastWriteTime.dwLowDateTime;
    LhsTime.HighPart = InfoLhs.ftLastWriteTime.dwHighDateTime;

    ULARGE_INTEGER RhsTime;
    RhsTime.LowPart = InfoRhs.ftLastWriteTime.dwLowDateTime;
    RhsTime.HighPart = InfoRhs.ftLastWriteTime.dwHighDateTime;

    const uint64_t LhsTimeVal = LhsTime.QuadPart;
    const uint64_t RhsTimeVal = RhsTime.QuadPart;
#elif ULANG_PLATFORM_POSIX
    struct stat InfoLhs = {};
    const bool bLhsExists = stat(FilePath, &InfoLhs) == 0;

    struct stat InfoRhs = {};
    const bool bRhsExists = stat(ComparisonPath, &InfoRhs) == 0;

    const uint64_t LhsTimeVal = InfoLhs.st_mtime;
    const uint64_t RhsTimeVal = InfoRhs.st_mtime;
#endif
    
    if (bLhsExists && bRhsExists)
    {
        return LhsTimeVal > RhsTimeVal;
    }
    else if (bLhsExists)
    {
        // Lhs is newer than a file that doesn't exist
        return true;
    }
    else if (bRhsExists)
    {
        // A file that doesn't exist is not newer than one that does
        return false;
    }
    // Both files do not exist, neither is newer
    return false;
}

static bool CreateDirectory_Internal(const char* DirPath)
{
#if ULANG_PLATFORM_WINDOWS
    return (!!CreateDirectoryA(DirPath, NULL)) || GetLastError() == ERROR_ALREADY_EXISTS;
#elif ULANG_PLATFORM_POSIX
    return mkdir(DirPath, 0755) == 0 || (errno == EEXIST);
#endif
}

bool CFileSystem::CreateDirectory(const char* DirPath)
{
    if (CreateDirectory_Internal(DirPath))
    {
        return true;
    }

    // Build the directory path
    CUTF8StringView Lhs, Rhs;
    if (uLang::SplitString(DirPath, '/', Lhs, Rhs, true)
        || uLang::SplitString(DirPath, '\\', Lhs, Rhs, true))
    {
        CUTF8String ParentPath(Lhs);
        if (!CreateDirectory(ParentPath.AsCString()))
        {
            return false;
        }
    }

    return CreateDirectory_Internal(DirPath);
}

bool CFileSystem::DeleteDirectory(const char* DirPath)
{
    bool bSuccess = EmptyDirectory(DirPath);

    if (bSuccess)
    {
#if ULANG_PLATFORM_WINDOWS
        if (!(!!RemoveDirectoryA(DirPath)))
        {
            return false;
        }
#elif ULANG_PLATFORM_POSIX
        if (rmdir(DirPath) != 0)
        {
            return false;
        }
#endif
    }

    return bSuccess;
}

bool CFileSystem::DoesDirectoryExist(const char* DirPath)
{
#if ULANG_PLATFORM_WINDOWS
    const DWORD Result = GetFileAttributesA(DirPath);
    return (Result != INVALID_FILE_ATTRIBUTES && (Result & FILE_ATTRIBUTE_DIRECTORY));
#elif ULANG_PLATFORM_POSIX
    struct stat Result;
    if (stat(DirPath, &Result) == 0)
    {
        return !!S_ISDIR(Result.st_mode);
    }
    else
    {
        return false;
    }
#endif
}

#if ULANG_PLATFORM_POSIX
void RecursiveMkdir(const char* DirectoryPath)
{
    char Path[PATH_MAX];
    const int NumBytesRequired = ::snprintf(Path, PATH_MAX, "%s", DirectoryPath);
    // Remove any trailing slash to normalize this path.
    if (Path[NumBytesRequired - 1] == '/')
    {
        Path[NumBytesRequired - 1] = 0;
    }
    // Go over each path component and call `mkdir` on each component.
    for (char* Ptr = Path + 1; Ptr != NULL; ++Ptr)
    {
        if (*Ptr == '/')
        {
            *Ptr = 0;  // Null-terminate the string to pass to `mkdir`.
            mkdir(Path, S_IRWXU);
            *Ptr = '/';  // Undo-null terminate so we can continue iterating on path components.
        }
    }
    mkdir(Path, S_IRWXU);
}
#endif

bool CFileSystem::CopyFile(const char* SourcePath, const char* DestinationPath)
{
    if (DoesFileExist(DestinationPath) && IsReadOnly(DestinationPath))
    {
        SetReadOnly(DestinationPath, false);
    }
#if ULANG_PLATFORM_WINDOWS
    const bool bCopyResult = CopyFileA(SourcePath, DestinationPath, false);
    return bCopyResult != 0;
#elif ULANG_PLATFORM_POSIX
    struct stat FileAttributes = {};
    if (stat(SourcePath, &FileAttributes) != 0)
    {
        ULANG_LOGF(Error, "Failed to retrieve file attributes for: %s : %s", SourcePath, strerror(errno));
        return false;
    }
    int SourceFileDescriptor = open(SourcePath, O_RDONLY);
    if (SourceFileDescriptor == -1)
    {
        return false;
    }
    // Make the destination folder if it doesn't exist.
    char DestinationPathTmp[PATH_MAX];
    const size_t DestinationPathLen = ::strlen(DestinationPath);
    memcpy(DestinationPathTmp, DestinationPath, DestinationPathLen);
    DestinationPathTmp[DestinationPathLen] = 0;
    const char* DestinationFolder = dirname(DestinationPathTmp);
    struct stat _ = {};
    if (stat(DestinationFolder, &_) != 0)
    {
        RecursiveMkdir(DestinationFolder);
    }
    // NOTE: (yiliang.siew) `copy_file_range` isn't available pre-4.5 Linux kernel.
    int DestinationFileDescriptor = open(DestinationPath, O_CREAT | O_WRONLY | O_TRUNC, S_IWUSR);
    if (DestinationFileDescriptor == -1)
    {
        ULANG_LOGF(Error, strerror(errno));
        close(SourceFileDescriptor);
        return false;
    }
#if ULANG_PLATFORM_MAC
    off_t NumBytesWritten = FileAttributes.st_size;
    const bool bWriteSuccess = !sendfile(SourceFileDescriptor, DestinationFileDescriptor, 0, &NumBytesWritten, NULL, 0);
#else // Linux
    const ssize_t NumBytesWritten = sendfile(DestinationFileDescriptor, SourceFileDescriptor, NULL, FileAttributes.st_size);
    const bool bWriteSuccess = NumBytesWritten == FileAttributes.st_size;
#endif
    if (!bWriteSuccess)
    {
        ULANG_LOGF(Error, strerror(errno));
    }
    // For convenience here, we're making the files +rwx.
    fchmod(DestinationFileDescriptor, S_IRUSR | S_IWUSR | S_IXUSR);

    close(SourceFileDescriptor);
    close(DestinationFileDescriptor);

    return bWriteSuccess;
#endif
}

bool CFileSystem::FindTempDir(CUTF8String& OutDir) const
{
    CUTF8StringBuilder PathBuilder;
    
#if ULANG_PLATFORM_WINDOWS
    char Buffer[FILENAME_MAX];
    GetTempPathA(FILENAME_MAX, Buffer);
    PathBuilder.Append(Buffer);
#elif ULANG_PLATFORM_MAC
    const NSFileManager* FileManager = [NSFileManager defaultManager];
    const NSString* TempDir = [[FileManager temporaryDirectory] path];
    if (TempDir == nil)
    {
        return false;
    }
    OutDir = CUTF8String([TempDir UTF8String]);
    return true;
#elif ULANG_PLATFORM_POSIX
    const char* TmpEnvVars[] = { "TMPDIR", "TMP", "TEMP", "TEMPDIR" };
    for (uint32_t EnvIndex = 0; EnvIndex < ULANG_COUNTOF(TmpEnvVars); ++EnvIndex)
    {
        char* Value = ::getenv(TmpEnvVars[EnvIndex]);
        if (Value)
        {
            PathBuilder.Append(Value);
            break;
        }
    }
    if (PathBuilder.IsEmpty())
    {
        PathBuilder.Append("/tmp");
    }
#else
#error "Unsupported platform for compilation."
#endif

    PathBuilder.TrimEnd('\\').TrimEnd('/');
    OutDir = FilePathUtils::NormalizePath(PathBuilder.ToStringView());

    return !PathBuilder.IsEmpty();
}

bool CFileSystem::MakeTempFile(CUTF8String& OutFilename)
{
#if ULANG_PLATFORM_WINDOWS
    char TempDirPath[MAX_PATH];
    GetTempPathA(MAX_PATH, TempDirPath);
    char TempFilename[MAX_PATH];
    UINT TmpFileValue = GetTempFileNameA(TempDirPath, "tmp", 0, TempFilename);
    if (TmpFileValue == 0)
    {
        return false;
    }
    OutFilename = uLang::CUTF8String(TempFilename);
    return true;

#elif ULANG_PLATFORM_MAC
    const NSFileManager* FileManager = [NSFileManager defaultManager];
    if (FileManager == nil)
    {
        return false;
    }
    const NSURL* TempDirURL = [FileManager temporaryDirectory];
    if (TempDirURL == nil)
    {
        return false;
    }
    NSUUID* UUID = [NSUUID UUID];
    if (UUID == nil)
    {
        return false;
    }
    const NSString* TempFilename = [[TempDirURL URLByAppendingPathComponent:[UUID UUIDString]] path];
    OutFilename = CUTF8String([TempFilename UTF8String]);
    return true;

#elif ULANG_PLATFORM_POSIX
    char FilenameTemplate[] = "/tmp/fileXXXXXX";
    const int Fd = mkstemp(FilenameTemplate);
    if (Fd == -1)
    {
        return false;
    }
    int CloseStat = close(Fd);
    OutFilename = CUTF8String(FilenameTemplate);
    return CloseStat == 0;
#else
#error "Unsupported platform for MakeTempFile()."
#endif
}

bool CFileSystem::EmptyDirectory(const char* DirPath, bool bRecursive)
{
    TArray<CUTF8String> FilesToRemove, DirsToRemove;
    const bool bIterateResult = IterateDirectory(DirPath, true,
        [&FilesToRemove, &DirsToRemove](const CUTF8StringView& FileName, const CUTF8StringView& Path, bool bIsDirectory)
        {
            if (bIsDirectory)
            {
                DirsToRemove.Add(FilePathUtils::CombinePaths(Path, FileName));
            }
            else
            {
                FilesToRemove.Add(FilePathUtils::CombinePaths(Path, FileName));
            }
            return true;
        });

    if (!bIterateResult)
    {
        return false;
    }

    // Remove all files
    for (const CUTF8String& Path : FilesToRemove)
    {
        if (IsReadOnly(Path.AsCString()))
        {
            if (!SetReadOnly(Path.AsCString(), false))
            {
                return false;
            }
        }
        if (!DeleteFile(Path.AsCString()))
        {
            return false;
        }
    }

    if (bRecursive)
    {
        // Remove longest paths first to ensure directories are empty when we remove them
        DirsToRemove.Sort([](const CUTF8String& Lhs, const CUTF8String& Rhs)
            {
                return Lhs.ByteLen() > Rhs.ByteLen();
            });

        // Remove all directories
        for (const CUTF8String& Path : DirsToRemove)
        {
#if ULANG_PLATFORM_WINDOWS
            if (!(!!RemoveDirectoryA(Path.AsCString())))
            {
                return false;
            }
#elif ULANG_PLATFORM_POSIX
            if (rmdir(Path.AsCString()) != 0)
            {
                return false;
            }
#endif
        }
    }

    return true;
}

bool CFileSystem::GetCurrentWorkingDirectory(CUTF8String& OutWorkingDir)
{
#if ULANG_PLATFORM_WINDOWS
    const DWORD NumBufferBytes = GetCurrentDirectoryA(0, nullptr);
    char* Buffer = (char*)malloc(NumBufferBytes);
    const bool bSucceeded = GetCurrentDirectoryA(NumBufferBytes, Buffer) != 0;
    if (bSucceeded)
    {
        OutWorkingDir = CUTF8String(Buffer);
    }
    free(Buffer);
    return bSucceeded;
#else
    char* Buffer = nullptr;
    for (size_t NumBufferBytes = 1024; NumBufferBytes < 1024*1024; NumBufferBytes *= 2)
    {
        Buffer = (char*)realloc(Buffer, NumBufferBytes);
        
        if (getcwd(Buffer, NumBufferBytes))
        {
            OutWorkingDir = CUTF8String(Buffer);
            free(Buffer);
            return true;
        }
        else if (errno != ERANGE)
        {
            free(Buffer);
            return false;
        }
    }
    free(Buffer);
    return false;
#endif
}

bool CFileSystem::SetCurrentWorkingDirectory(const char* DirPath)
{
#if ULANG_PLATFORM_WINDOWS
    return SetCurrentDirectoryA(DirPath) != 0;
#else
    return chdir(DirPath) == 0;
#endif
}

bool CFileSystem::IsReadOnly(const char* Filename)
{
#if ULANG_PLATFORM_WINDOWS
    const DWORD OriginalFileAttributes = ::GetFileAttributesA(Filename);
    if (OriginalFileAttributes == INVALID_FILE_ATTRIBUTES)
    {
        ULANG_ENSUREF("Could not retrieve file attributes for: %s", Filename);
        return false;
    }
    return OriginalFileAttributes & FILE_ATTRIBUTE_READONLY;
#elif ULANG_PLATFORM_POSIX
    return (access(Filename, W_OK) == -1) && (errno = EACCES);
#else
    static_assert(false, "Unsupported platform for compilation!");
#endif
}

bool CFileSystem::SetReadOnly(const char* Filename, const bool bReadOnly)
{
#if ULANG_PLATFORM_WINDOWS
    const DWORD OriginalFileAttributes = ::GetFileAttributesA(Filename);
    if (OriginalFileAttributes == INVALID_FILE_ATTRIBUTES)
    {
        return false;
    }
    bool bStat = false;
    if (bReadOnly)
    {
        bStat = ::SetFileAttributesA(Filename, OriginalFileAttributes | FILE_ATTRIBUTE_READONLY);
    }
    else
    {
        bStat = ::SetFileAttributesA(Filename, OriginalFileAttributes & ~(FILE_ATTRIBUTE_READONLY));
    }
    return bStat;
#elif ULANG_PLATFORM_POSIX
    struct stat FileAttributes = {};
    const int StatResult = stat(Filename, &FileAttributes);
    if (StatResult != 0)
    {
        return false;
    }
    if (bReadOnly)
    {
        return chmod(Filename, FileAttributes.st_mode & ~(S_IWUSR)) == 0;
    }
    else
    {
        return chmod(Filename, FileAttributes.st_mode | S_IWUSR) == 0;
    }
#else
    static_assert(false, "Unsupported platform for compilation!");
#endif
}

} // namespace uLang
