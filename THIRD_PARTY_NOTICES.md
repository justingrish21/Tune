# Third-party notices

Tune is free software under the GNU General Public License v3 (see `LICENSE`).
It is built from the following third-party components.

| Component | Where | Licence |
|---|---|---|
| Tracktion Engine | `external/tracktion_engine` (git submodule) | GPLv3 or later, or commercial |
| JUCE 9 | `external/tracktion_engine/modules/juce` (git submodule) | AGPLv3, or commercial |
| Steinberg ASIO SDK 2.3.4 (Windows builds only) | downloaded at configure time | GPLv3, or proprietary |
| Inter typeface | `resources/fonts` | SIL Open Font License 1.1 (`resources/fonts/OFL-Inter.txt`) |
| Lucide icons | `resources/icons` | ISC (`resources/icons/LICENSE-Lucide.txt`) |
| LAME 3.100 (MP3 encoder) | downloaded at configure time (`cmake/Dependencies.cmake`) | LGPL 2 or later (compatible with GPLv3) |
| Catch2 v3 (tests only, not shipped) | downloaded at configure time | Boost Software License 1.0 |

## About JUCE's AGPLv3

GPLv3 section 13 allows Tune's GPLv3 code to be combined with JUCE's AGPLv3 code. The
JUCE parts of a Tune binary stay under AGPLv3, so anyone distributing Tune, or offering it
to users over a network, must meet the AGPLv3 terms for those parts (in practice: make the
complete corresponding source available, which this repository does).

## VST and Audio Unit

Tune hosts VST3 plugins through JUCE's VST3 hosting code, which includes Steinberg's
VST3 SDK under its MIT-style licence. VST is a registered trademark of Steinberg Media
Technologies GmbH. Audio Unit hosting on macOS uses Apple's system frameworks.
