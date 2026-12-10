# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

from PIL import Image

def MakeIcon(prefix, output):
    sizes = [256, 64, 48, 32, 24, 16]
    images = []
    for size in sizes:
        print(f"Loading {prefix}_{size}.png")
        image = Image.open(f"{prefix}_{size}.png")
        images.append(image)
    print(f"Creating {output}")
    images[0].save(f"{output}", append_images=images)

MakeIcon("icon", "icon.ico")
