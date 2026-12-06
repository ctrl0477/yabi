#!/usr/bin/env python3

import sys
import Cocoa

if len(sys.argv) != 3:
    print(f"usage: {sys.argv[0]} <icon_path> <binary_path>", file=sys.stderr)
    sys.exit(1)

icon_path = sys.argv[1]
binary_path = sys.argv[2]

image = Cocoa.NSImage.alloc().initWithContentsOfFile_(icon_path)
if image is None:
    print(f"could not load icon image from '{icon_path}'..", file=sys.stderr)
    sys.exit(1)

result = Cocoa.NSWorkspace.sharedWorkspace().setIcon_forFile_options_(image, binary_path, 0)
if not result:
    print(f"could not set icon for file '{binary_path}'..", file=sys.stderr)
    sys.exit(1)
