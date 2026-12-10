# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

from gym import logger


set_level = logger.set_level
DEBUG = logger.DEBUG
INFO = logger.INFO
WARN = logger.WARN
ERROR = logger.ERROR
DISABLED = logger.DISABLED


def debug(msg, *args):
    logger.debug('unreal.mladapter: ' + msg, *args)

def info(msg, *args):
    logger.info('unreal.mladapter: ' + msg, *args)

def warn(msg, *args):
    logger.warn('unreal.mladapter: ' + msg, *args)

def error(msg, *args):
    logger.error('unreal.mladapter: ' + msg, *args)

def get_level():
    return logger.MIN_LEVEL
