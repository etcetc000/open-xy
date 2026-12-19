"""Open-XY machines / versions."""
import re
from ..formats import require


# Version history lives in CHANGELOG.md.
IDLE_SDK = (1, 22)
PLAYER_DRAWING_SDK = (1, 26)
MACHINE_TITLE_SDK = (1, 32)
SDK_VERSION = (1, 47)  # frozen v1 ceiling and default for v1 starters
V2_VERSION = (2, 0, 0)
# Select one contract per machine. A definition schema is independent of that selection.
V2_RANGE = re.compile(r'(?:\^2\.(0|[1-9][0-9]*)(?:\.(0|[1-9][0-9]*))?|'
                      r'>=2\.(0|[1-9][0-9]*)(?:\.(0|[1-9][0-9]*))? <3)')


def sdk_version(text):
    """A machine's declared SDK version, checked against this SDK."""
    require(text is not None, 'machine.json needs "sdk": "%d.%d". A machine from before SDK 1.0: '
            'see docs/migration/v1-to-v2.md' % SDK_VERSION)
    if isinstance(text, str) and (match := V2_RANGE.fullmatch(text)):
        minor, patch, lower_minor, lower_patch = match.groups()
        minimum = (2, int(minor or lower_minor), int(patch or lower_patch or 0))
        require(minimum <= V2_VERSION, f'The machine targets SDK {text}, newer than this SDK')
        return V2_VERSION[:2]
    require(isinstance(text, str) and re.fullmatch(r'\d+\.\d+', text), 'machine.json needs "sdk": "<major>.<minor>" for v1 or a v2 range such as "^2.0"')
    major, minor = map(int, text.split('.'))
    current = '%d.%d' % SDK_VERSION
    require(major == SDK_VERSION[0] and minor <= SDK_VERSION[1],
            f'The machine targets SDK {text}; this SDK is {current} and builds {SDK_VERSION[0]}.0 to {current}')
    return major, minor


def require_sdk(version, minimum, feature):
    """A feature newer than the SDK version the machine declares is refused, not misread."""
    require(version >= minimum, f'{feature} needs "sdk": "%d.%d" in machine.json' % minimum)
