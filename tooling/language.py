"""The C++ language standard every SDK and machine unit compiles with.

One declaration covers the device compiler (GNU dialect, tooling/native.py), the browser preview
(tooling/preview.py) and every host compile: machine tests, CPU estimates and the SDK's own tests.
Changing the standard changes this line only.
"""

CXX_STANDARD = 17
DEVICE_STD = f'-std=gnu++{CXX_STANDARD}'
PORTABLE_STD = f'-std=c++{CXX_STANDARD}'
