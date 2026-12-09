# Third-party notices

The code of this repository is MIT licensed (see LICENSE). It includes the following third-party components, each under its own license
(the license texts are kept next to the code):

| Component | Location | License |
| :--- | :--- | :--- |
| Dear ImGui | `third_party/imgui/` | MIT (`third_party/imgui/LICENSE.txt`) |
| imgui_nx (Switch backend: deko3d + libnx input) | `third_party/imgui_nx/` | MIT (`third_party/imgui_nx/LICENSE`, `NOTICE`) |
| GLFW (PC preview only) | `third_party/glfw/` | zlib/libpng (`third_party/glfw/LICENSE.md`) |
| stb_image_write | `third_party/stb/` | MIT or public domain (see the header of the file) |
| zlib (vendored: inflate/deflate, crc32) | `game/include/game/zlib/` and `game/src/zlib_*.cpp` | zlib license (`game/include/game/zlib/LICENSE`) |
| CA certificate bundle | `framework/resources/cacert.pem` | MPL-2.0 (the Mozilla CA list, as packaged by curl) |

Linked at build time (not part of this repository): libnx (ISC), deko3d (zlib), libcurl (curl license), mbedTLS (Apache-2.0) and zlib,
all linked from the devkitPro portlibs; see their licenses. The binary release page of the app carries the same notice.
