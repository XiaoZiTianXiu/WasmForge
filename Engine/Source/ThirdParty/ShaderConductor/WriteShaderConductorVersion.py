# Copyright Epic Games, Inc. All Rights Reserved.

"""
Writes ShaderConductorVersion.txt beside the ShaderConductor binaries of one host.

FDxcModuleWrapper and FShaderConductorModuleWrapper (ShaderCompilerCommon) use this file as the version of the
ShaderConductor and DXC binaries in place of a hash of the binaries. The version is a digest of the ShaderConductor
source tree. The binaries of every host that are built from the same source have the same version, and a shader
format that is compiled with them can have the same version on every host. A host whose binaries are not rebuilt keeps
the version of the source it was last built from.

Every Build_ShaderConductor_* script runs this after copying the binaries.
Run it from the same workspace state that the binaries were built from:
    python3 WriteShaderConductorVersion.py <BinariesDir>
"""

import hashlib
import os
import sys

VERSION_FILE_NAME = "ShaderConductorVersion.txt"

# Directories, relative to the root of the source tree, that are not inputs to the binaries' behavior:
# - lib: build outputs that are submitted with the binaries.
# - Build: the build directory of the Mac script.
# - PGO: profiles that change how the Windows binaries are optimized, which are updated after building the binaries.
# - Source/Tests/Data/Result: outputs that the tests write when a comparison fails, which can run as part of the build.
EXCLUDED_RELATIVE_DIRS = {"lib", "Build", "PGO", "Source/Tests/Data/Result"}

# Directories and files that the build, source control or the host's file browser can leave anywhere in the tree.
EXCLUDED_DIRS = {"__pycache__", ".git", ".vs"}
EXCLUDED_FILES = {".DS_Store", "Thumbs.db", "desktop.ini"}
EXCLUDED_EXTENSIONS = {".pyc"}


def compute_version(source_dir):
	"""Returns a digest of every file in source_dir, independent of the host and of the line endings of the workspace."""
	def raise_error(error):
		raise error

	def to_relative_path(path):
		return os.path.relpath(path, source_dir).replace(os.sep, "/")

	relative_paths = []
	# A directory that cannot be read would otherwise be skipped silently and change the version.
	for dir_path, dir_names, file_names in os.walk(source_dir, onerror=raise_error):
		dir_names[:] = [name for name in dir_names if name not in EXCLUDED_DIRS and to_relative_path(os.path.join(dir_path, name)) not in EXCLUDED_RELATIVE_DIRS]
		for file_name in file_names:
			if file_name in EXCLUDED_FILES or os.path.splitext(file_name)[1].lower() in EXCLUDED_EXTENSIONS:
				continue
			relative_paths.append(to_relative_path(os.path.join(dir_path, file_name)))
	relative_paths.sort()

	hasher = hashlib.sha256()
	for relative_path in relative_paths:
		with open(os.path.join(source_dir, relative_path), "rb") as file:
			data = file.read().replace(b"\r\n", b"\n")
		encoded_path = relative_path.encode("utf-8")
		hasher.update(len(encoded_path).to_bytes(8, "little"))
		hasher.update(encoded_path)
		hasher.update(len(data).to_bytes(8, "little"))
		hasher.update(data)
	return hasher.hexdigest()


def main():
	if len(sys.argv) not in (2, 3):
		print("Usage: WriteShaderConductorVersion.py <BinariesDir> [<SourceDir>]")
		return 1

	binaries_dir = sys.argv[1]
	source_dir = sys.argv[2] if len(sys.argv) == 3 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "ShaderConductor")
	if not os.path.isdir(binaries_dir):
		print(f"Binaries directory {binaries_dir} does not exist")
		return 1
	if not os.path.isdir(source_dir):
		print(f"Source directory {source_dir} does not exist")
		return 1

	version = compute_version(source_dir)
	version_path = os.path.join(binaries_dir, VERSION_FILE_NAME)
	with open(version_path, "w", newline="\n") as file:
		file.write(version + "\n")
	print(f"Wrote ShaderConductor version {version} to {version_path}")
	return 0


if __name__ == "__main__":
	sys.exit(main())
