# subtitles
This filter reads subtitle files, and the text tracks of films, and gives them as one WebVTT file, that a browser shows over its video.

## How to use it

Browsers read WebVTT and no other format. The `universal-track_1` element, inside a
`<video>`, gives them the file that this filter makes:

```html
<video src="film.mp4" controls>
  <track is="universal-track_1" default src="film.srt" registry="https://registry.bevara.ddns.net"
         using="mm_solver_minimal_1.0.9" with="subtitles_1">
</video>
```

For the text track of an MP4 film, name the film in `src`, a full solver (1.0.18 for
`tx3g`) and both filters: `with="isobmff_1;subtitles_1"`. The first text track is read.

## What is read

| | Files | Kept |
|---|---|---|
| SubRip | `.srt` | italics, bold, underline, colours, `{\an8}` |
| WebVTT | `.vtt` | everything: the file is given back in UTF-8 |
| SubStation Alpha | `.ass`, `.ssa` | styles, italics, bold, underline, colours, one of nine places. No drawings, karaoke, fonts, moves nor exact positions |
| TTML | `.ttml`, `.dfxp`, `.itt` | IMSC text, EBU-TT-D, SMPTE-TT: styles, regions, timing of paragraphs and spans, ruby, vertical text. Subtitles that are pictures are refused |
| EBU STL | `.stl` (EBU Tech 3264) | the five alphabets, italics, underline, teletext colours, place. Told from 3D models by its content |
| Scenarist SCC | `.scc` (CEA-608) | the first channel: pop-on, roll-up and paint-on captions, colours, italics, place |
| Digital cinema | `.xml` | Interop and SMPTE ST 428-7 text, not encrypted |
| Tracks | MP4: `tx3g`, `wvtt`, `stpp` | the same, sample by sample |

UTF-8, UTF-16 and Windows-1252 text is told apart. Backgrounds, sizes and fonts are left
to the browser and to the settings of the viewer. EBU STL times count from the start of the
programme that the header gives. The filter waits for the end of the source: it is for
films, not for live subtitles.

## Checks

- On the 70 EBU STL, SCC, TTML and SubRip files that [ttconv](https://github.com/sandflow/ttconv)
  tests itself with, the same words are on screen at the same moments as with ttconv, but
  where the two differ by choice: teletext codes count as spaces here, subtitles that
  overlap are both shown, and a caption painted on screen appears line by line.
- SubRip and SubStation Alpha were compared with ffmpeg.
- 12,000 damaged files and 320,000 random samples, run natively with the address and
  undefined behaviour sanitizers of clang: none crashes or runs forever.

## Licence

LGPL-2.1-or-later: see [LICENCE](LICENCE).

## Requirements

[CMake](https://cmake.org/) is used as a build system. To install it, follow
[Debian build instructions](developing_in_debian.md).

[Emscripten SDK](https://emscripten.org/) is required for building
WebAssembly artifacts. To install it, follow the
[Download and Install](https://emscripten.org/docs/getting_started/downloads.html)
guide:

```bash
cd $OPT

# Get the emsdk repo.
git clone https://github.com/emscripten-core/emsdk.git

# Enter that directory.
cd emsdk

# Download and install the latest SDK tools.
./emsdk install latest

# Make the "latest" SDK "active" for the current user. (writes ~/.emscripten file)
./emsdk activate latest
```

## Building the accessor

```bash
# Setup EMSDK and other environment variables. In practice EMSDK is set to be
# $OPT/emsdk.
source $OPT/emsdk/emsdk_env.sh

# Assuming you are in the root level of the cloned repo :
emcmake cmake .
emmake make
```

Once built, you can use and distribute webifc_1.wasm with your universal tags.

## Documentation

For more details, please visit our documentation at https://bevara.com/documentation/develop/.
