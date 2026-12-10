// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "uLang/SourceProject/IFileSystem.h"
#include "uLang/Common/Text/UTF8String.h"

namespace uLang
{

class VERSEPROGRAMHOSTSERVICES_API CFileSystem final : public IFileSystem
{
public:
    //~ Begin IFileSystem interface
    virtual bool IterateDirectory(const char* Directory, bool bRecursive, const CFileDirectoryVisitor& Visitor, bool bIsVisitorThreadSafe = false) override;
    virtual bool FileRead(const char* FilePath, const CFileMemAllocator& Allocator) override;
    virtual bool FileWrite(const char* FilePath, const char* Output, const size_t ByteSize, const IFileSystem::EWriteFlags WriteFlags = IFileSystem::EWriteFlags::None) override;
    virtual bool DeleteFile(const char* FilePath) override;
    virtual bool IsFileNewer(const char* FilePath, const char* ComparisonPath) override;
    virtual bool CopyFile(const char* SourcePath, const char* DestinationPath) override;
    virtual bool DoesFileExist(const char* FilePath) override;
    virtual bool GetFilenameOnDisk(const char* FilePath, CUTF8String& OutFilenameOnDisk) override;
    virtual bool CreateDirectory(const char* DirPath) override;
    virtual bool DeleteDirectory(const char* DirPath) override;
    virtual bool DoesDirectoryExist(const char* DirPath) override;

    /**
     * Retrieves the path of the directory designated for temporary files.
     * On Windows/MacOS, this returns the designated temporary directory for the current user.
     * On Linux, this will create a new temporary directory.
     *
     * @param OutDirectory    Storage for the directory path.
     *
     * @return    `true` if the directory was retrieved successfully, `false` otherwise.
     */
    virtual bool FindTempDir(CUTF8String& OutDir) const override;

    /// @copydoc IFileSystem::MakeTempFile(CUTF8String& OutFilename)
    virtual bool MakeTempFile(CUTF8String& OutFilename) override;

    virtual bool GetCurrentWorkingDirectory(CUTF8String& OutWorkingDirectory) override;
    virtual bool SetCurrentWorkingDirectory(const char* DirPath) override;
    virtual bool IsReadOnly(const char* Filename) override;
    virtual bool SetReadOnly(const char* Filename, const bool bReadOnly) override;

    //~ End IFileSystem interface
    bool EmptyDirectory(const char* DirPath, bool bRecursive = true);
};

}
