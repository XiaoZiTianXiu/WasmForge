#!/bin/bash
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

# Fixes for case sensitive filesystem.
echo "Fixing inconsistent case in filenames."
for BASE in Content/Editor/Slate Content/Slate Documentation/Source/Shared/Icons; do
	if [ ! -d $BASE ]; then
		continue;
	fi
	find $BASE -name "*.PNG" | while read PNG_UPPER; do
		png_lower="$(echo "$PNG_UPPER" | sed 's/.PNG$/.png/')"
		if [ ! -f "$png_lower" ]; then
			PNG_UPPER=$(basename "$PNG_UPPER")
			echo "$png_lower -> $PNG_UPPER"
			# link, and not move, to make it usable with Perforce workspaces
			ln -sf "`basename "$PNG_UPPER"`" "$png_lower"
		fi
	done
done
