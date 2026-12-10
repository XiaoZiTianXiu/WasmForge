# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import os
import unrealcmd
import ctypes

class Notify(unrealcmd.Cmd):
    """ Flash the console window (if possible) to get the user's attention """

    def main(self):
        if os.name == "nt":
            ctypes.windll.user32.FlashWindow(ctypes.windll.kernel32.GetConsoleWindow(), True )
        else:
            print("Notify is not supported by this OS")