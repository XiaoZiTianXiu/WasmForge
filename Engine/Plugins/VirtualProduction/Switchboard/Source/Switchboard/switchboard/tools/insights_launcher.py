# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

from switchboard.config import CONFIG
from .application_launcher import ApplicationLauncher

class InsightsLauncher(ApplicationLauncher):
    ''' Manages launching Switchboard Listener '''

    def __init__(self, name:str = 'UnrealInsights'):
        super().__init__(name)

    #~Begin ApplicationLauncher interface
    def exe_path(self):
        return CONFIG.engine_exe_path(CONFIG.ENGINE_DIR.get_value(), "UnrealInsights")
    #~End ApplicationLauncher interface
