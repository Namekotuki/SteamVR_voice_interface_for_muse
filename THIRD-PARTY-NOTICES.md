# Third-party notices

This project's own code and documentation are under the
MIT License from b22 onward (see [LICENSE](LICENSE));
versions up to b21 were CC0 1.0 Universal. The components
below are not covered by the MIT License; they remain under their own
licenses, and their notices must be preserved when
redistributing builds that include them.

## OpenVR SDK

- Copyright (c) 2015, Valve Corporation
- License: BSD 3-Clause
- Bundled: `openvr_api.dll` (Windows),
  `libopenvr_api.so` (Steam Frame standalone)
- The full license text ships in releases as
  `LICENSE-openvr.txt`. Source:
  https://github.com/ValveSoftware/openvr

Redistribution and use in source and binary forms, with or
without modification, are permitted provided that the
copyright notice, the list of conditions, and the
disclaimer in `LICENSE-openvr.txt` are retained, and
neither the name of the copyright holder nor the names of
its contributors are used to endorse or promote products
derived from this software without specific prior written
permission. The software is provided "AS IS", without
warranty of any kind.

## Microsoft WebView2

- Copyright Microsoft Corporation
- License: BSD-style license (see `LICENSE-webview2.txt`
  shipped in Windows releases)
- Bundled: `WebView2Loader.dll` (Windows only). The
  WebView2 runtime itself is provided by Windows and is
  not bundled.

## Noto Sans CJK JP

- Copyright 2014-2021 Adobe, with Reserved Font Name
  'Source'. Noto Sans CJK is a trademark of Google Inc.
- License: SIL Open Font License, Version 1.1
  (https://openfontlicense.org)
- Use in this project: the Japanese UI glyphs
  (`src/jp_font.hpp`) are bitmap renderings derived from
  Noto Sans CJK JP Bold. See `LICENSE-noto.txt`.
  Source: https://github.com/notofonts/noto-cjk
