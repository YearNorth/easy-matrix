# Third-party notices

EasyMatrix: Copyright (C) 2026 YearNorth, GPL-2.0-or-later. See LICENSE.

The plugin dynamically uses libobs and the OBS frontend API (OBS Project, GPL-2.0-or-later) and Qt 6.11 (Qt Project / The Qt Company, available under LGPL/GPL/commercial licenses). These libraries are supplied by the user's OBS installation and are not copied into the EasyMatrix download. Build SDK versions, official download URLs and integrity hashes are pinned in scripts/bootstrap-*. Source archives include the plugin source and build scripts; the experimental standalone app is not part of the binary release.

OBS: https://github.com/obsproject/obs-studio/tree/33.0.1
Qt dependencies: https://github.com/obsproject/obs-deps/releases/tag/2026-07-15
SIMDe 0.8.2: https://github.com/simd-everywhere/simde/tree/v0.8.2
obs-websocket 5.7.6 plugin API header (src/obs-websocket-api.h, GPL-2.0-or-later): https://github.com/obsproject/obs-websocket/blob/5.7.6/lib/obs-websocket-api.h

SIMDe headers may contribute inline code through the OBS SDK. Their MIT notice follows:

Copyright (c) 2017 Evan Nemerson <evan@nemerson.com>

Permission is hereby granted, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
